//! One selected RUN from the existing RUN summary, not session-wide totals.
use super::{Metadata, WatchMetadata, WatchView};
use crate::meter_session::MeterSession;
use serde::Serialize;
use std::{
    sync::{Arc, Mutex, Weak},
    time::{Duration, Instant},
};

pub struct RunSummaryInput {
    pub epoch: u64,
    pub generation: u64,
    pub run: u64,
    pub first: u64,
    pub last: u64,
    pub observations: u64,
    pub rate: u32,
    pub channels: u8,
    pub exact_timeline: bool,
    pub range: [[f64; 3]; 4],
    pub maximum_true_peak: f64,
    pub clip_events: [u64; 2],
}
#[derive(Serialize)]
struct RunRange {
    min: f64,
    max: f64,
    mean: f64,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    measurement_epoch: u64,
    generation: u64,
    run_epoch: u64,
    first_observed_frames: u64,
    last_observed_frames: u64,
    observations: u64,
    sample_rate_hz: u32,
    channels: u8,
    exact_timeline: bool,
    lufs_m: Option<RunRange>,
    lufs_s: Option<RunRange>,
    lufs_i: Option<f64>,
    true_peak_max_dbtp: Option<f64>,
    psr_db: Option<RunRange>,
    correlation: Option<RunRange>,
    clip_events: Vec<u64>,
}
#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) struct Receipt {
    epoch: u64,
    generation: u64,
    run: u64,
    end: u64,
}
impl Receipt {
    fn is_same_run(self, other: Self) -> bool {
        self.epoch == other.epoch && self.generation == other.generation && self.run == other.run
    }
}
pub(super) struct StampedRun {
    at: Instant,
    receipt: Receipt,
    session: Weak<Mutex<MeterSession>>,
    json: String,
}
impl RunSummaryInput {
    fn wire(&self) -> Option<Wire> {
        if !(8000..=384_000).contains(&self.rate)
            || !matches!(self.channels, 1 | 2)
            || [
                self.epoch,
                self.generation,
                self.run,
                self.first,
                self.last,
                self.observations,
            ]
            .iter()
            .any(|n| *n == 0 || *n > 9_007_199_254_740_991)
            || self.last < self.first
            || self.clip_events.iter().any(|n| *n > 9_007_199_254_740_991)
        {
            return None;
        }
        let rounded = |v: f64| {
            let n = (v * 100.0).round() / 100.0;
            if n == 0.0 {
                0.0
            } else {
                n
            }
        };
        let range = |index: usize, bounds: std::ops::RangeInclusive<f64>| {
            let [min, max, mean] = self.range[index];
            (min <= mean && mean <= max && [min, max, mean].iter().all(|v| bounds.contains(v)))
                .then(|| RunRange {
                    min: rounded(min),
                    max: rounded(max),
                    mean: rounded(mean),
                })
        };
        Some(Wire {
            version: 1,
            measurement_epoch: self.epoch,
            generation: self.generation,
            run_epoch: self.run,
            first_observed_frames: self.first,
            last_observed_frames: self.last,
            observations: self.observations,
            sample_rate_hz: self.rate,
            channels: self.channels,
            exact_timeline: self.exact_timeline,
            lufs_m: range(0, -400.0..=400.0),
            lufs_s: range(1, -400.0..=400.0),
            lufs_i: None,
            true_peak_max_dbtp: (-400.0..=400.0)
                .contains(&self.maximum_true_peak)
                .then(|| rounded(self.maximum_true_peak)),
            psr_db: range(2, -400.0..=400.0),
            correlation: range(3, -1.0..=1.0),
            clip_events: self.clip_events[..usize::from(self.channels)].to_vec(),
        })
    }
}
impl WatchMetadata {
    pub fn observe_run_summary(
        &self,
        input: Option<RunSummaryInput>,
        session: Option<&Arc<Mutex<MeterSession>>>,
    ) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = row.opened.is_some()
            && !row.blind
            && !self.blind_barrier.load(super::Ordering::Acquire)
            && row.view.is_some_and(WatchView::is_run_summary);
        let prior = row.meter_run_summary.as_deref();
        if let Some((input, session)) = input.filter(|_| allowed).zip(session) {
            let receipt = Receipt {
                epoch: input.epoch,
                generation: input.generation,
                run: input.run,
                end: input.last,
            };
            if let Some(json) = input
                .wire()
                .and_then(|wire| serde_json::to_string(&wire).ok())
                .filter(|v| v.len() <= 1536)
            {
                let same_end = prior.filter(|p| p.receipt == receipt);
                if row.last_meter_run_summary.is_some_and(|last| {
                    last.is_same_run(receipt)
                        && (last.end > receipt.end
                            || (last.end == receipt.end && same_end.is_none()))
                }) || same_end.is_some_and(|p| p.json == json)
                {
                    return;
                }
                // A visible range edit may change the aggregate without a new
                // observation. Neither an edit nor withdrawal resets the clock.
                let at = same_end.map_or_else(Instant::now, |p| p.at);
                let row = Arc::make_mut(&mut row);
                row.last_meter_run_summary = Some(receipt);
                row.meter_run_summary = Some(Arc::new(StampedRun {
                    at,
                    receipt,
                    session: Arc::downgrade(session),
                    json,
                }));
                return;
            }
        }
        if prior.is_some() {
            Arc::make_mut(&mut row).meter_run_summary = None;
        }
    }
}
pub(super) fn append(wire: &mut String, row: &Metadata, now: Instant, max: usize) {
    let Some(p) = row.meter_run_summary.as_ref() else {
        return;
    };
    let Some(age) = now.checked_duration_since(p.at) else {
        return;
    };
    const KEY: &str = ",\"meter_run_summary\":";
    if age >= Duration::from_millis(1500) || wire.len() + KEY.len() + p.json.len() > max {
        return;
    }
    // A seek can retire the run while the editor still holds its last summary.
    // The writer needs a fresh receipt, not just the editor's cached deadline.
    let current = p.session.upgrade().and_then(|session| {
        let session = session.try_lock().ok()?;
        session.current_time_run()
    });
    if !current.is_some_and(|(span, run, observed)| {
        span.epoch == p.receipt.epoch
            && span.generation == p.receipt.generation
            && run == p.receipt.run
            && observed
                .checked_sub(p.receipt.end)
                .is_some_and(|lag| lag <= u64::from(span.sample_rate) * 2)
    }) {
        return;
    }
    wire.pop();
    wire.push_str(KEY);
    wire.push_str(&p.json);
    wire.push('}');
}
