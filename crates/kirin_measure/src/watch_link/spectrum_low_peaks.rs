//! Reuses the actual FREQ LOW POST peak-tag observations.
use super::{Metadata, WatchMetadata, WatchView};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

pub struct LowPeaksInput<'a> {
    pub rate: u32,
    pub end: i64,
    pub continuity: u64,
    pub points: &'a [(f32, f32)],
}
#[derive(Serialize)]
struct Peak {
    hz: f32,
    db: Option<f64>,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    unit: &'static str,
    min_hz: u16,
    max_hz: u16,
    sample_rate_hz: u32,
    end_sample_exclusive: i64,
    peaks: Vec<Peak>,
}
pub(super) struct StampedLowPeaks {
    at: Instant,
    json: String,
}
impl WatchMetadata {
    pub fn observe_spectrum_low_peaks(&self, input: Option<LowPeaksInput<'_>>) {
        let Ok(mut current) = self.inner.lock() else {
            return;
        };
        let prior = current.spectrum_low_peaks.as_deref();
        let allowed = current.opened.is_some()
            && !current.blind
            && !self.blind_barrier.load(super::Ordering::Acquire)
            && current.view.is_some_and(WatchView::is_frequency_spectrum);
        if let Some(input) = input.filter(|p| {
            allowed
                && p.continuity != 0
                && (8000..=384_000).contains(&p.rate)
                && p.end.unsigned_abs() <= 9_007_199_254_740_991
                && p.points.len() <= 3
                && p.points.iter().all(|(hz, _)| (20.0..=300.0).contains(hz))
        }) {
            if current
                .last_spectrum_low_peaks
                .is_some_and(|(stream, rate, end)| {
                    stream == input.continuity && rate == input.rate && input.end <= end
                })
            {
                return;
            }
            let round = |v: f32| (v * 100.0).round() / 100.0;
            let row = Wire {
                version: 1,
                unit: "dBFS",
                min_hz: 20,
                max_hz: 300,
                sample_rate_hz: input.rate,
                end_sample_exclusive: input.end,
                peaks: input
                    .points
                    .iter()
                    .map(|(hz, db)| Peak {
                        hz: round(*hz),
                        db: super::spectrum_compare::db(*db),
                    })
                    .collect(),
            };
            if let Some(json) = serde_json::to_string(&row).ok().filter(|v| v.len() <= 512) {
                let metadata = Arc::make_mut(&mut current);
                metadata.last_spectrum_low_peaks = Some((input.continuity, input.rate, input.end));
                metadata.spectrum_low_peaks = Some(Arc::new(StampedLowPeaks {
                    at: Instant::now(),
                    json,
                }));
                return;
            }
        }
        if prior.is_some() {
            Arc::make_mut(&mut current).spectrum_low_peaks = None;
        }
    }
}
pub(super) fn append(wire: &mut String, row: &Metadata, now: Instant, max: usize) {
    let Some(p) = row.spectrum_low_peaks.as_ref() else {
        return;
    };
    let Some(age) = now.checked_duration_since(p.at) else {
        return;
    };
    const KEY: &str = ",\"spectrum_low_peaks\":";
    if age < Duration::from_millis(1500) && wire.len() + KEY.len() + p.json.len() <= max {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(&p.json);
        wire.push('}');
    }
}
