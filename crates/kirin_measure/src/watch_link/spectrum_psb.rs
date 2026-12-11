//! PSB shares, not decibels. Each Bark bin is a difference of normalized shares.
use super::{Metadata, WatchMetadata, WatchView};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

pub struct PsbInput {
    pub rate: u32,
    pub aperture: u32,
    pub channels: u8,
    pub end: i64,
    pub state_epoch: i64,
    pub shares: [f64; 20],
}

#[derive(Serialize)]
struct Wire {
    version: u8,
    unit: &'static str,
    psb_delta_ratio: [f64; 20],
    psb_delta_db: Option<f64>,
    bark_start: u8,
    bark_step: f32,
    end_sample_exclusive: i64,
    aperture_samples: u32,
    sample_rate_hz: u32,
    channels: u8,
}

pub(super) struct StampedPsb {
    at: Instant,
    end: i64,
    epoch: i64,
    rate: u32,
    json: String,
}

impl PsbInput {
    fn checked(&self) -> Option<Wire> {
        if !(8000..=384_000).contains(&self.rate)
            || !matches!(self.channels, 1 | 2)
            || !self.rate.is_multiple_of(10)
            || self.rate / 10 != self.aperture
            || self.end <= self.state_epoch
            || self.end.unsigned_abs() > 9_007_199_254_740_991
            || self.end % i64::from(self.aperture) != 0
            || self.state_epoch % i64::from(self.aperture) != 0
            || self.shares.iter().any(|n| !(-1.0..=1.0).contains(n))
            || self.shares.iter().sum::<f64>().abs() >= 0.02
        {
            return None;
        }
        Some(Wire {
            version: 1,
            unit: "ratio",
            psb_delta_db: None,
            psb_delta_ratio: self.shares.map(|value| {
                let v = (value * 1_000_000.0).round() / 1_000_000.0;
                if v == 0.0 {
                    0.0
                } else {
                    v
                }
            }),
            bark_start: 0,
            bark_step: 1.2,
            end_sample_exclusive: self.end,
            aperture_samples: self.aperture,
            sample_rate_hz: self.rate,
            channels: self.channels,
        })
    }
}

impl WatchMetadata {
    pub fn observe_spectrum_psb(&self, input: Option<PsbInput>) {
        let Ok(mut current) = self.inner.lock() else {
            return;
        };
        let eligible = current.opened.is_some()
            && !current.blind
            && current.view.is_some_and(WatchView::is_frequency_delta)
            && !self.blind_barrier.load(super::Ordering::Acquire);
        let prior = current.spectrum_psb.as_deref();
        if let Some((input, wire)) = input
            .filter(|_| eligible)
            .and_then(|input| input.checked().map(|wire| (input, wire)))
        {
            // An equal endpoint never refreshes the clock, but invalid evidence
            // for it must withdraw the old reading instead of preserving it.
            if prior.is_some_and(|p| {
                p.epoch == input.state_epoch && p.rate == input.rate && input.end <= p.end
            }) {
                return;
            }
            if let Some(json) = serde_json::to_string(&wire)
                .ok()
                .filter(|wire| wire.len() <= 1536)
            {
                Arc::make_mut(&mut current).spectrum_psb = Some(Arc::new(StampedPsb {
                    at: Instant::now(),
                    end: input.end,
                    epoch: input.state_epoch,
                    rate: input.rate,
                    json,
                }));
                return;
            }
        }
        if prior.is_some() {
            Arc::make_mut(&mut current).spectrum_psb = None;
        }
    }
}

pub(super) fn append(wire: &mut String, row: &Metadata, now: Instant, max: usize) {
    let Some(p) = row.spectrum_psb.as_ref() else {
        return;
    };
    let Some(age) = now.checked_duration_since(p.at) else {
        return;
    };
    const KEY: &str = ",\"spectrum_psb\":";
    if age < Duration::from_millis(1500) && wire.len() + KEY.len() + p.json.len() <= max {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(&p.json);
        wire.push('}');
    }
}
