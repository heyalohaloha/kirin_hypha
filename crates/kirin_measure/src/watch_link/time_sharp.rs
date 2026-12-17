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
pub(super) struct Receipt {
    absolute: bool,
    mode: u8,
    channels: u8,
    rate: u32,
    epoch: i64,
    generation: Option<u64>,
    endpoint: i64,
}

impl Receipt {
    fn covers(self, other: Self) -> bool {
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
impl WatchMetadata {
    pub fn observe_time_sharp(&self, input: Option<SharpInput>) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = row.opened.is_some()
            && !row.blind
            && !self.blind_barrier.load(super::Ordering::Acquire)
            && row.view.is_some_and(WatchView::is_sharp_time);
        let prior = row.time_sharp.as_deref();
        if let Some(p) = input.filter(|_| allowed) {
            let receipt = Receipt {
                absolute: p.absolute,
                mode: p.mode,
                channels: p.channels,
                rate: p.rate,
                epoch: p.epoch,
                generation: p.generation,
                endpoint: p.endpoint,
            };
            let wire = p.wire();
            // A gap or a hidden view removes the projection, not the receipt.
            if wire.is_some() && row.last_time_sharp.is_some_and(|last| last.covers(receipt)) {
                return;
            }
            if let Some(json) = wire
                .and_then(|v| serde_json::to_string(&v).ok())
                .filter(|v| v.len() <= 2048)
            {
                let current = Arc::make_mut(&mut row);
                current.last_time_sharp = Some(receipt);
                current.time_sharp = Some(Arc::new(Stamp {
                    at: Instant::now(),
                    is_time: true,
                    json,
                }));
                return;
            }
        }
        if prior.is_some() {
            Arc::make_mut(&mut row).time_sharp = None;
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
        row.time_sharp.as_ref()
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
