//! U26/D01: plan separate two-channel stimulus passes for a 2×2 matrix.
//! No host connection, sample emission, or inference of a measured channel.

use crate::measure_probe_signal::{Probe, ProbeError, ProbePlan, ProbeTable};

#[path = "measure_analysis/stereo_transfer.rs"]
mod analysis;
pub use analysis::{StereoCapturedPass, StereoTransferBin, StereoTransferCell};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum StereoStimulusBasis {
    LeftRight,
    MidSide,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum StereoStimulusAxis {
    Left,
    Right,
    Mid,
    Side,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum StereoPlanError {
    InvalidLevel,
    WrongAxis,
    InvalidWaveform(ProbeError),
}

pub struct StereoSweepPlan {
    basis: StereoStimulusBasis,
    source: ProbeTable,
}

impl StereoSweepPlan {
    /// The peak is a per-channel bound. It is not a downstream meter,
    /// listening safety guarantee, or permission to start a probe.
    pub fn prepare(
        basis: StereoStimulusBasis,
        rate_hz: u32,
        peak_dbfs: f64,
        peak_ceiling_dbfs: f64,
    ) -> Result<Self, StereoPlanError> {
        if !(-120.0..=0.0).contains(&peak_ceiling_dbfs)
            || !(-120.0..=peak_ceiling_dbfs).contains(&peak_dbfs)
        {
            return Err(StereoPlanError::InvalidLevel);
        }
        let source = ProbePlan {
            rate_hz,
            seed: 0,
            sync_peak_dbfs: None,
            probe: Probe::Sweep { peak_dbfs },
        }
        .build_offline()
        .map_err(StereoPlanError::InvalidWaveform)?;
        Ok(Self { basis, source })
    }

    pub fn passes(&self) -> [StereoStimulusAxis; 2] {
        use StereoStimulusAxis::{Left, Mid, Right, Side};
        match self.basis {
            StereoStimulusBasis::LeftRight => [Left, Right],
            StereoStimulusBasis::MidSide => [Mid, Side],
        }
    }

    /// Axis mapping is fixed for the entire pass. The MID/SIDE factors invert
    /// the analyzer's M=(L+R)/2, S=(L-R)/2. No phase or time adjustment here.
    pub fn render_pass_offline(
        &self,
        axis: StereoStimulusAxis,
    ) -> Result<Box<[[f32; 2]]>, StereoPlanError> {
        use StereoStimulusAxis::{Left, Mid, Right, Side};
        if !self.passes().contains(&axis) {
            return Err(StereoPlanError::WrongAxis);
        }
        let factors = match axis {
            Left => [1.0, 0.0],
            Right => [0.0, 1.0],
            Mid => [1.0, 1.0],
            Side => [1.0, -1.0],
        };
        Ok(self
            .source
            .samples()
            .iter()
            .map(|&value| [value * factors[0], value * factors[1]])
            .collect())
    }
}
