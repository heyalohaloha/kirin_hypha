//! Exact Sharp observations and the independent current Reference needle.
use super::{Metadata, WatchMetadata, WatchView};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

#[derive(Clone, Copy)]
pub struct SharpInput {
    pub absolute: bool,
    pub mode: u8,
    pub channels: u8,
    pub rate: u32,
    pub aperture: u32,
    pub endpoint: i64,
    pub epoch: i64,
    pub generation: Option<u64>, // exposed by the absolute source; paired source has no such field
    /// PRE, POST, Delta for comparison; Sharp, M, TP for absolute.
    pub values: [f64; 3],
}
#[derive(Clone, Copy, Serialize)]
pub struct SharpNeedle {
    pub reference_revision: u64,
    pub cue_zero_acum: f64,
    pub needle_delta_acum: Option<f64>,
}
#[derive(Serialize)]
struct SharpWire {
    version: u8,
    mode: &'static str,
    sharp_acum: Option<f64>,
    pre_sharp_acum: Option<f64>,
    delta_acum: Option<f64>,
    absolute_acum: Option<f64>,
    lufs_m: Option<f64>,
    true_peak_dbtp: Option<f64>,
    channel_values_acum: [Option<f64>; 2],
    channels: u8,
    sample_rate_hz: u32,
    aperture_samples: u32,
    end_sample_exclusive: i64,
}
#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum Receipt {
    Warming(u32),
    Measured(Measurement),
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) struct Measurement {
    absolute: bool,
    mode: u8,
    channels: u8,
    rate: u32,
    epoch: i64,
    generation: Option<u64>,
    run: u32,
    endpoint: i64,
}

impl Receipt {
    fn run(self) -> u32 {
        match self {
            Self::Warming(run) => run,
            Self::Measured(point) => point.run,
        }
    }

    fn covers(self, other: Measurement) -> bool {
        match self {
            Self::Warming(run) => {
                other.absolute && (other.run == 0 || other.run.wrapping_sub(run) >= 0x8000_0000)
            }
            Self::Measured(point) => point.covers(other),
        }
    }
}

impl Measurement {
    fn covers(self, other: Self) -> bool {
        if self.absolute && other.absolute && self.run != 0 && other.run != 0 {
            // Same serial arithmetic as the editor. An old run cannot renew the lease,
            // even when its last endpoint is ahead of the new run.
            return match other.run.wrapping_sub(self.run) {
                0 => self.endpoint >= other.endpoint,
                distance => distance >= 0x8000_0000,
            };
        }
        self.absolute == other.absolute
            && self.mode == other.mode
            && self.channels == other.channels
            && self.rate == other.rate
            && self.epoch == other.epoch
            && self.generation == other.generation
            && self.endpoint >= other.endpoint
    }
}

pub(super) struct Stamp {
    at: Instant,
    is_time: bool,
    json: String,
}
fn number(v: f64, min: f64, max: f64) -> Option<f64> {
    (min..=max).contains(&v).then(|| {
        let n = (v * 1000.0).round() / 1000.0;
        if n == 0.0 {
            0.0
        } else {
            n
        }
    })
}
impl SharpInput {
    fn wire(self) -> Option<SharpWire> {
        if !(8000..=384_000).contains(&self.rate)
            || !self.rate.is_multiple_of(10)
            || !matches!(self.channels, 1 | 2)
            || self.aperture != self.rate / 10
            || self.mode > 2
            || (self.channels == 1 && self.mode != 0)
            || self.endpoint <= self.epoch
            || self.endpoint.unsigned_abs() > 9_007_199_254_740_991
        {
            return None;
        }
        let [a, b, c] = self.values;
        let sharp = number(if self.absolute { a } else { b }, 0.0, 100.0);
        if sharp.is_none() && !self.absolute {
            return None;
        }
        Some(SharpWire {
            version: 1,
            mode: match self.mode {
                1 => "MID",
                2 => "SIDE",
                _ => "LR",
            },
            sharp_acum: sharp,
            pre_sharp_acum: (!self.absolute).then(|| number(a, 0.0, 100.0)).flatten(),
            delta_acum: (!self.absolute).then(|| number(c, -100.0, 100.0)).flatten(),
            absolute_acum: self.absolute.then_some(sharp).flatten(),
            lufs_m: self.absolute.then(|| number(b, -400.0, 400.0)).flatten(),
            true_peak_dbtp: self.absolute.then(|| number(c, -400.0, 400.0)).flatten(),
            channel_values_acum: [(self.channels == 1).then_some(sharp).flatten(), None],
            channels: self.channels,
            sample_rate_hz: self.rate,
            aperture_samples: self.aperture,
            end_sample_exclusive: self.endpoint,
        })
    }
}
#[derive(Clone, Default)]
pub(super) struct SharpState {
    receipt: Option<Receipt>,
    grace: Option<(Instant, Arc<Stamp>)>,
}

impl Metadata {
    pub(super) fn clear_time_sharp(&mut self) {
        self.time_sharp = None;
        self.sharp_state.grace = None;
    }

    fn begin_sharp_wait(&mut self, run: u32, since: Instant) {
        if run != 0 {
            if let Some(last) = self
                .sharp_state
                .receipt
                .map(Receipt::run)
                .filter(|r| *r != 0)
            {
                if !(1..0x8000_0000).contains(&run.wrapping_sub(last)) {
                    return;
                }
            }
            self.sharp_state.receipt = Some(Receipt::Warming(run));
        }
        // A second cut advances the serial fence without starting a new grace period.
        if let Some(value) = self.time_sharp.take() {
            self.sharp_state.grace = Some((since, value));
        }
    }
}

impl WatchMetadata {
    pub fn observe_time_sharp(&self, input: Option<SharpInput>) {
        self.observe_time_sharp_in_run(input, 0);
    }

    pub fn observe_time_sharp_in_run(&self, input: Option<SharpInput>, run: u32) {
        self.observe_time_sharp_at(input, run, Instant::now(), None);
    }

    /// An empty absolute run may have lost its serial along with the input clock.
    pub fn observe_time_sharp_wait(&self, run: u32) {
        self.observe_time_sharp_at(None, run, Instant::now(), Some(run));
    }

    pub fn observe_time_sharp_at(
        &self,
        input: Option<SharpInput>,
        run: u32,
        at: Instant,
        waiting: Option<u32>,
    ) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = row.opened.is_some()
            && !row.blind
            && !self.blind_barrier.load(super::Ordering::Acquire)
            && row.view.is_some_and(WatchView::is_sharp_time);
        if allowed && input.is_none() && (run != 0 || waiting.is_some()) {
            Arc::make_mut(&mut row).begin_sharp_wait(run, at);
            return;
        }
        if let Some(p) = input.filter(|_| allowed) {
            let receipt = Measurement {
                absolute: p.absolute,
                mode: p.mode,
                channels: p.channels,
                rate: p.rate,
                epoch: p.epoch,
                generation: p.generation,
                run: if p.absolute { run } else { 0 },
                endpoint: p.endpoint,
            };
            let wire = p.wire();
            // A gap or a hidden view removes the projection, not the receipt.
            if wire.is_some()
                && row
                    .sharp_state
                    .receipt
                    .is_some_and(|last| last.covers(receipt))
            {
                return;
            }
            if let Some(json) = wire
                .and_then(|v| serde_json::to_string(&v).ok())
                .filter(|v| v.len() <= 2048)
            {
                let current = Arc::make_mut(&mut row);
                current.sharp_state.receipt = Some(Receipt::Measured(receipt));
                current.sharp_state.grace = None;
                current.time_sharp = Some(Arc::new(Stamp {
                    at,
                    is_time: true,
                    json,
                }));
                if let Some(next) = waiting {
                    current.begin_sharp_wait(next, at);
                }
                return;
            }
        }
        if row.time_sharp.is_some() || row.sharp_state.grace.is_some() {
            Arc::make_mut(&mut row).clear_time_sharp();
        }
    }
    pub fn observe_sharp_needle(&self, input: Option<SharpNeedle>) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = row.opened.is_some()
            && !row.blind
            && !self.blind_barrier.load(super::Ordering::Acquire)
            && row.view.is_some_and(WatchView::is_sharp_needle);
        let next = input
            .filter(|p| {
                allowed && p.reference_revision > 0 && p.reference_revision <= 9_007_199_254_740_991
            })
            .and_then(|p| {
                Some(SharpNeedle {
                    reference_revision: p.reference_revision,
                    cue_zero_acum: number(p.cue_zero_acum, 0.0, 100.0)?,
                    needle_delta_acum: p.needle_delta_acum.and_then(|v| number(v, -100.0, 100.0)),
                })
            })
            .and_then(|p| serde_json::to_string(&p).ok())
            .map(|json| {
                Arc::new(Stamp {
                    at: Instant::now(),
                    is_time: false,
                    json,
                })
            });
        if next.is_some() || row.sharp_needle.is_some() {
            Arc::make_mut(&mut row).sharp_needle = next;
        }
    }
}
pub(super) fn append(wire: &mut String, row: &Metadata, now: Instant, max: usize, view: WatchView) {
    let entry = if view.is_sharp_time() {
        row.time_sharp.as_ref().or_else(|| {
            let (since, stamp) = row.sharp_state.grace.as_ref()?;
            (now.checked_duration_since(*since)? < crate::absolute_timeline::RUN_GRACE)
                .then_some(stamp)
        })
    } else if view.is_sharp_needle() {
        row.sharp_needle.as_ref()
    } else {
        None
    };
    let Some(p) = entry else { return };
    let Some(age) = now.checked_duration_since(p.at) else {
        return;
    };
    let (key, tail, ttl) = if p.is_time {
        (",\"time_sharp\":", "}", 1500)
    } else {
        (",\"time_sharp\":{\"version\":1,\"cue_zero\":", "}}", 600)
    };
    if age < Duration::from_millis(ttl)
        && wire.len() + key.len() + p.json.len() + tail.len() - 1 <= max
    {
        wire.pop();
        wire.push_str(key);
        wire.push_str(&p.json);
        wire.push_str(tail);
    }
}

#[test]
fn warming_run_expires_sharp_without_another_editor_poll() {
    let meta = WatchMetadata::default();
    let view = WatchView::from_codes(2, 6, 1, 1).unwrap();
    meta.set_window(Some(1), Some(view));
    let input = SharpInput {
        absolute: true,
        mode: 0,
        channels: 2,
        rate: 48_000,
        aperture: 4_800,
        endpoint: 4_800,
        epoch: 0,
        generation: Some(1),
        values: [1.5, -18.0, -3.0],
    };
    meta.observe_time_sharp_in_run(Some(input), 1);
    let before = Instant::now();
    meta.observe_time_sharp_in_run(None, 2);
    let after = Instant::now();
    let row = meta.inner.lock().unwrap();
    let mut wire = "{}".to_owned();
    append(
        &mut wire,
        &row,
        before + Duration::from_millis(699),
        2048,
        view,
    );
    assert!(wire.contains("time_sharp"));
    wire = "{}".to_owned();
    append(
        &mut wire,
        &row,
        after + Duration::from_millis(700),
        2048,
        view,
    );
    assert_eq!(wire, "{}");
}

#[test]
fn sharp_replay_at_same_endpoint_replaces_only_the_prior_run() {
    let meta = WatchMetadata::default();
    let view = WatchView::from_codes(2, 6, 1, 1).unwrap();
    meta.set_window(Some(1), Some(view));
    let mut input = SharpInput {
        absolute: true,
        mode: 0,
        channels: 2,
        rate: 48_000,
        aperture: 4_800,
        endpoint: 96_000,
        epoch: 0,
        generation: Some(7),
        values: [1.5, -18.0, -3.0],
    };
    let stamp = || meta.inner.lock().unwrap().time_sharp.clone();
    meta.observe_time_sharp_in_run(Some(input), 15);
    assert!(stamp().is_some());
    meta.observe_time_sharp(None);
    meta.observe_time_sharp_in_run(Some(input), 15);
    assert!(stamp().is_none());
    input.values[0] = 2.5;
    meta.observe_time_sharp_in_run(Some(input), 16);
    let new = stamp().unwrap();
    let json: serde_json::Value = serde_json::from_str(&new.json).unwrap();
    assert_eq!(json["absolute_acum"], 2.5);
    assert_eq!(json["end_sample_exclusive"], 96_000);
    assert!(json.get("run_id").is_none());
    input.values[0] = 3.5;
    for (run, end) in [(16, 96_000), (16, 4_800), (15, 100_800)] {
        input.endpoint = end;
        meta.observe_time_sharp_in_run(Some(input), run);
        assert!(Arc::ptr_eq(&stamp().unwrap(), &new));
    }
    let mut wire = "{}".to_owned();
    let row = meta.inner.lock().unwrap();
    append(
        &mut wire,
        &row,
        new.at + Duration::from_millis(1500),
        2048,
        view,
    );
    assert_eq!(wire, "{}");
}

#[test]
fn warming_laps_watch_rejects_old_values_and_accepts_first_shorter_endpoint() {
    let meta = WatchMetadata::default();
    let view = WatchView::from_codes(2, 6, 1, 1).unwrap();
    meta.set_window(Some(1), Some(view));
    let mut input = SharpInput {
        absolute: true,
        mode: 0,
        channels: 2,
        rate: 48_000,
        aperture: 4_800,
        endpoint: 96_000,
        epoch: 0,
        generation: Some(7),
        values: [1.5, -18.0, -3.0],
    };
    let stamp = || meta.inner.lock().unwrap().time_sharp.clone();
    meta.observe_time_sharp_in_run(Some(input), u32::MAX);
    assert!(stamp().is_some());
    meta.observe_time_sharp_in_run(None, 1);
    meta.observe_time_sharp_in_run(None, 2);
    input.endpoint += 4800;
    meta.observe_time_sharp_in_run(Some(input), 1);
    assert!(stamp().is_none());
    input.endpoint = 9600;
    meta.observe_time_sharp_in_run(Some(input), 2);
    let new = stamp().unwrap();
    meta.observe_time_sharp_in_run(None, 1);
    meta.observe_time_sharp_in_run(None, 2);
    assert!(Arc::ptr_eq(&stamp().unwrap(), &new));
    assert!(!new.json.contains("run_id"));
}

#[test]
fn busy_editor_at_800_ms_cannot_renew_sharp_at_850_ms() {
    let meta = WatchMetadata::default();
    let view = WatchView::from_codes(2, 6, 1, 1).unwrap();
    meta.set_window(Some(1), Some(view));
    let input = SharpInput {
        absolute: true,
        mode: 0,
        channels: 2,
        rate: 48_000,
        aperture: 4_800,
        endpoint: 4_800,
        epoch: 0,
        generation: Some(1),
        values: [1.5, -18.0, -3.0],
    };
    let start = Instant::now();
    let at = |ms| start + Duration::from_millis(ms);
    let wire = |ms| {
        let mut wire = "{}".to_owned();
        append(&mut wire, &meta.inner.lock().unwrap(), at(ms), 2048, view);
        wire
    };
    meta.observe_time_sharp_at(Some(input), 1, start, None);
    assert!(wire(0).contains("\"absolute_acum\":1.5"));
    for i in 1..=7 {
        meta.observe_time_sharp_at(None, i + 1, at(u64::from(i) * 100), None);
    }
    assert!(wire(799).contains("time_sharp"));
    assert_eq!(wire(800), "{}");
    assert_eq!(wire(850), "{}");
    meta.observe_time_sharp_at(Some(input), 8, at(900), Some(9));
    assert!(wire(1_599).contains("time_sharp"));
    assert_eq!(wire(1_600), "{}");
    meta.observe_time_sharp_at(Some(input), 9, at(1_700), None);
    meta.observe_time_sharp_at(None, 0, at(1_800), Some(0));
    assert!(wire(2_499).contains("time_sharp"));
    assert_eq!(wire(2_500), "{}");
}
