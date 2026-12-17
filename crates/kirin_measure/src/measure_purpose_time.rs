//! U25/D01: prepare a coherent attack/release stimulus and its exact windows.
//! Non-RT preparation only: no host, capture, or authority to emit.
use std::num::NonZeroU8;
use std::ops::Range;

use crate::measure_probe_signal::{LevelStep, Probe, ProbePlan, ProbeTable};

pub const REFERENCE_CARRIER_HZ: u32 = 1000;
pub const REFERENCE_LEVELS_DBFS: [f64; 2] = [-30.0, -6.0];
const SECTION_SECONDS: u32 = 2;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum DynamicsPlanError {
    InvalidRate,
    InvalidCarrier,
    InvalidLevelOrCeiling,
    InvalidWaveform,
}

#[derive(Debug)]
pub struct DynamicsTimingPlan {
    rate_hz: u32,
    carrier_hz: u32,
    levels_dbfs: [f64; 2],
    peak_ceiling_dbfs: f64,
    repeats: NonZeroU8,
    steps: [LevelStep; 3],
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct DynamicsBodyWindows {
    pub initial_low: Range<u32>,
    /// Separate stimulus transition and high endpoint within the same body window.
    pub attack_and_high: Range<u32>,
    pub release_and_final_low: Range<u32>,
}

impl DynamicsTimingPlan {
    /// The reference uses 1 kHz, −30 → −6 → −30 dBFS, two seconds per step.
    /// Other allowed frequencies/levels are explicit so low-band studies can
    /// preserve their provenance rather than inheriting the reference label.
    pub fn prepare(
        rate_hz: u32,
        carrier_hz: u32,
        levels_dbfs: [f64; 2],
        peak_ceiling_dbfs: f64,
        repeats: NonZeroU8,
    ) -> Result<Self, DynamicsPlanError> {
        if !(8_000..=384_000).contains(&rate_hz) {
            return Err(DynamicsPlanError::InvalidRate);
        }
        if carrier_hz == 0 || u64::from(carrier_hz) * 100 > u64::from(rate_hz) * 45 {
            return Err(DynamicsPlanError::InvalidCarrier);
        }
        let [lower, upper] = levels_dbfs;
        if !(-120.0..=0.0).contains(&peak_ceiling_dbfs)
            || !(-120.0..=0.0).contains(&lower)
            || !(-120.0..=0.0).contains(&upper)
            || lower >= upper
            || upper > peak_ceiling_dbfs
        {
            return Err(DynamicsPlanError::InvalidLevelOrCeiling);
        }
        let frames = rate_hz * SECTION_SECONDS;
        Ok(Self {
            rate_hz,
            carrier_hz,
            levels_dbfs,
            peak_ceiling_dbfs,
            repeats,
            steps: [lower, upper, lower].map(|peak_dbfs| LevelStep { frames, peak_dbfs }),
        })
    }

    pub fn settings(&self) -> (u32, u32, [f64; 2], f64, NonZeroU8) {
        (
            self.rate_hz,
            self.carrier_hz,
            self.levels_dbfs,
            self.peak_ceiling_dbfs,
            self.repeats,
        )
    }

    /// Coordinates inside the body, not DAW position or observations.
    pub fn body_windows(&self) -> DynamicsBodyWindows {
        let n = self.steps[0].frames;
        DynamicsBodyWindows {
            initial_low: 0..n,
            attack_and_high: n..2 * n,
            release_and_final_low: 2 * n..3 * n,
        }
    }

    /// This table intentionally has no pilot. A separate exact synchronization
    /// proof is required before comparing two captured PRE/POST envelopes.
    pub fn render_offline(&self) -> Result<ProbeTable, DynamicsPlanError> {
        ProbePlan {
            rate_hz: self.rate_hz,
            seed: 0,
            sync_peak_dbfs: None,
            probe: Probe::Steps {
                hz: f64::from(self.carrier_hz),
                steps: &self.steps,
            },
        }
        .build_offline()
        .map_err(|_| DynamicsPlanError::InvalidWaveform)
    }
}
