//! U24/D01: short tone burst preparation, not the U25 level-step recipe.
//! The silent windows are planned, not proof of capture silence or safe routing.

use std::num::NonZeroU32;
use std::ops::Range;

const CARRIER_HZ: u32 = 1_000;
const BURST_CYCLES: u32 = 10;
const MAX_SECONDS: u32 = 8;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum BurstPlanError {
    InvalidRate,
    NonCoherentLength,
    InvalidLevel,
    InvalidWindows,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct BurstWindows {
    pub baseline: Range<u32>,
    pub tone_body: Range<u32>,
    /// Excludes the one-cycle Hann edge at each end.
    pub plateau: Range<u32>,
    pub tail: Range<u32>,
}

#[derive(Debug)]
pub struct TimeBurstPlan {
    sample_rate_hz: u32,
    level_bound_dbfs: f64,
    windows: BurstWindows,
}

impl TimeBurstPlan {
    /// Non-RT; no default quiet or tail lengths substituted for the caller.
    /// A host must separately prove routing, synchronization and quiet floor.
    pub fn prepare(
        sample_rate_hz: u32,
        level_bound_dbfs: f64,
        peak_ceiling_dbfs: f64,
        quiet_before: NonZeroU32,
        quiet_after: NonZeroU32,
    ) -> Result<Self, BurstPlanError> {
        if !(8_000..=384_000).contains(&sample_rate_hz) {
            return Err(BurstPlanError::InvalidRate);
        }
        if !(-120.0..=0.0).contains(&peak_ceiling_dbfs)
            || !(-120.0..=peak_ceiling_dbfs).contains(&level_bound_dbfs)
        {
            return Err(BurstPlanError::InvalidLevel);
        }
        let body_numerator = sample_rate_hz * BURST_CYCLES;
        if body_numerator % CARRIER_HZ != 0 {
            return Err(BurstPlanError::NonCoherentLength);
        }
        let tone_start = quiet_before.get();
        let tone_end = tone_start
            .checked_add(body_numerator / CARRIER_HZ)
            .ok_or(BurstPlanError::InvalidWindows)?;
        let tail_end = tone_end
            .checked_add(quiet_after.get())
            .filter(|&frames| frames <= sample_rate_hz * MAX_SECONDS)
            .ok_or(BurstPlanError::InvalidWindows)?;
        let edge_frames = sample_rate_hz.div_ceil(CARRIER_HZ);
        Ok(Self {
            sample_rate_hz,
            level_bound_dbfs,
            windows: BurstWindows {
                baseline: 0..tone_start,
                tone_body: tone_start..tone_end,
                plateau: (tone_start + edge_frames)..(tone_end - edge_frames),
                tail: tone_end..tail_end,
            },
        })
    }

    pub fn windows(&self) -> &BurstWindows {
        &self.windows
    }

    /// Prepare a single baseband table: the authorized caller, not this
    /// module, owns L/R routing and any measured source or observation.
    pub fn render_offline(&self) -> Box<[f64]> {
        let omega = std::f64::consts::TAU * f64::from(CARRIER_HZ)
            / f64::from(self.sample_rate_hz);
        let cycles = f64::from(BURST_CYCLES);
        let magnitude = 10.0_f64.powf(self.level_bound_dbfs / 20.0);
        let mut samples = vec![0.0_f64; self.windows.tail.end as usize];
        let start = self.windows.tone_body.start as usize;
        let end = self.windows.tone_body.end as usize;
        for (n, sample) in samples[start..end].iter_mut().enumerate() {
            let frame = n as f64;
            let t_cycles = frame * f64::from(CARRIER_HZ) / f64::from(self.sample_rate_hz);
            let from_edge = t_cycles.min(cycles - t_cycles).clamp(0.0, 1.0);
            let envelope = 0.5 * (1.0 - (std::f64::consts::PI * from_edge).cos());
            *sample = magnitude * envelope * (omega * frame).sin();
        }
        samples.into_boxed_slice()
    }
}
