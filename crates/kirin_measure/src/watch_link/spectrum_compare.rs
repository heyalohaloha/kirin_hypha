//! One same-window PRE/POST spectrum observation, not a display cache.
use super::{WatchMetadata, WatchView};
use crate::spectrum::{SpectrumChannelMode, SpectrumDifference};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

const EXACT_JS_INT: u64 = 9_007_199_254_740_991;
const FIELD_LIMIT: usize = 6_144;
const FRESH: Duration = Duration::from_millis(1500);

#[derive(Serialize)]
struct Compare {
    version: u8,
    end_sample_exclusive: i64,
    sample_rate_hz: u32,
    aperture_samples: u32,
    min_hz: f32,
    max_hz: f32,
    channel_mode: &'static str,
    channels: u8,
    raw: Raw,
    shape: Shape,
}

#[derive(Serialize)]
struct Raw {
    raw_delta_db: Vec<Option<f64>>,
}
#[derive(Serialize)]
struct Shape {
    shape_delta_db: Vec<Option<f64>>,
    energy_delta_db: Option<f64>,
}

pub(super) fn db(value: f32) -> Option<f64> {
    (-400.0..=400.0).contains(&value).then(|| {
        let rounded = (f64::from(value) * 100.0).round() / 100.0;
        if rounded == 0.0 {
            0.0
        } else {
            rounded
        }
    })
}

impl Compare {
    fn admitted_mode(source: &SpectrumDifference) -> Option<&'static str> {
        let rate = source.sample_rate;
        let (low, high) = (source.min_hz, source.max_hz);
        let mode = match (source.channels, source.channel_mode) {
            (1 | 2, SpectrumChannelMode::Lr) => "lr",
            (2, SpectrumChannelMode::Mid) => "mid",
            (2, SpectrumChannelMode::Side) => "side",
            _ => return None,
        };
        if !(8000..=384_000).contains(&rate)
            || source.aperture_samples == 0
            || source.presentation_end_samples.unsigned_abs() > EXACT_JS_INT
            || !(0.0..high).contains(&low)
            || !(low..=rate as f32 * 0.5).contains(&high)
        {
            return None;
        }
        source
            .raw_db
            .iter()
            .any(|value| (-400.0..=400.0).contains(value))
            .then_some(mode)
    }

    fn new(source: &SpectrumDifference, mode: &'static str) -> Self {
        Self {
            version: 1,
            end_sample_exclusive: source.presentation_end_samples,
            sample_rate_hz: source.sample_rate,
            aperture_samples: source.aperture_samples,
            min_hz: source.min_hz,
            max_hz: source.max_hz,
            channel_mode: mode,
            channels: source.channels,
            raw: Raw {
                raw_delta_db: source.raw_db.iter().copied().map(db).collect(),
            },
            shape: Shape {
                shape_delta_db: source
                    .shape_db
                    .iter()
                    .zip(source.shape_valid)
                    .map(|(&n, valid)| if valid { db(n) } else { None })
                    .collect(),
                energy_delta_db: source.energy_delta_db.and_then(db),
            },
        }
    }
}

pub(super) struct StampedCompare {
    continuity: u64,
    end: i64,
    at: Instant,
    json: String,
}

impl WatchMetadata {
    /// Non-RT. The exact current Spectrum exchange supplied this observation.
    /// Re-reading the same end alone never renews its deadline.
    pub fn observe_spectrum_compare(&self, source: Option<&SpectrumDifference>, continuity: u64) {
        let Ok(mut current) = self.inner.lock() else {
            return;
        };
        let eligible = current.opened.is_some()
            && !current.blind
            && current.view.is_some_and(WatchView::is_frequency_delta)
            && !self.blind_barrier.load(super::Ordering::Acquire);
        let next = source
            .filter(|_| eligible && continuity != 0)
            .and_then(|delta| Compare::admitted_mode(delta).map(|mode| (delta, mode)));
        if let Some((next, mode)) = next {
            // Same-end valid polls must not renew freshness. A malformed or
            // newly unavailable observation for that end withdraws the old curve.
            if current.spectrum_compare.as_ref().is_some_and(|prior| {
                prior.continuity == continuity && next.presentation_end_samples <= prior.end
            }) {
                return;
            }
            let json = serde_json::to_string(&Compare::new(next, mode)).ok();
            if let Some(json) = json.filter(|json| json.len() <= FIELD_LIMIT) {
                Arc::make_mut(&mut current).spectrum_compare = Some(Arc::new(StampedCompare {
                    continuity,
                    end: next.presentation_end_samples,
                    at: Instant::now(),
                    json,
                }));
                return;
            }
        }
        if current.spectrum_compare.is_some() {
            Arc::make_mut(&mut current).spectrum_compare = None;
        }
    }
}

pub(super) fn append(wire: &mut String, row: &super::Metadata, now: Instant, max: usize) {
    let Some(sample) = row.spectrum_compare.as_ref() else {
        return;
    };
    let Some(age) = now.checked_duration_since(sample.at) else {
        return;
    };
    const KEY: &str = ",\"spectrum_compare\":";
    if age < FRESH && wire.len() + KEY.len() + sample.json.len() <= max {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(&sample.json);
        wire.push('}');
    }
}
