//! U28/D01: prepare identical stimuli after two explicitly different histories.
//! No playback, capture control, or HISTORY/VARYING verdict.

use std::ops::Range;

use crate::measure_probe_signal::{Probe, ProbeError, ProbePlan, ProbeTable};

const PRECONDITION_SECONDS: u32 = 2;
const PINK_PEAK_DBFS: f64 = -6.0;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum HistoryCondition {
    Quiet,
    SeededPink,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum HistoryPlanError {
    InvalidCeiling,
    UnexpectedReadoutShape,
    InvalidWaveform(ProbeError),
}

pub struct HistoryStimulusPlan {
    loud_prefix: ProbeTable,
    shared_body: ProbeTable,
}

impl HistoryStimulusPlan {
    pub const REPEATS_PER_CONDITION: usize = 3;

    /// The body is held once and reused unchanged. A sync prefix inside
    /// the body would overwrite the immediate history being compared.
    pub fn prepare(
        body: ProbePlan<'_>,
        conditioning_seed: u64,
        peak_ceiling_dbfs: f64,
    ) -> Result<Self, HistoryPlanError> {
        if !(-120.0..=0.0).contains(&peak_ceiling_dbfs) || PINK_PEAK_DBFS > peak_ceiling_dbfs {
            return Err(HistoryPlanError::InvalidCeiling);
        }
        let Probe::Sine {
            hz,
            frames,
            peak_dbfs,
        } = body.probe
        else {
            return Err(HistoryPlanError::UnexpectedReadoutShape);
        };
        let cycles = hz * f64::from(frames) / f64::from(body.rate_hz);
        if body.sync_peak_dbfs.is_some()
            || !cycles.is_finite()
            || cycles < 1.0
            || (cycles - cycles.round()).abs() > 1e-8
        {
            return Err(HistoryPlanError::UnexpectedReadoutShape);
        }
        if !(-120.0..=peak_ceiling_dbfs).contains(&peak_dbfs) {
            return Err(HistoryPlanError::InvalidCeiling);
        }
        let shared_body = body
            .build_offline()
            .map_err(HistoryPlanError::InvalidWaveform)?;
        let loud_prefix = ProbePlan {
            rate_hz: shared_body.rate_hz(),
            seed: conditioning_seed,
            sync_peak_dbfs: None,
            probe: Probe::Pink {
                frames: shared_body.rate_hz() * PRECONDITION_SECONDS,
                peak_dbfs: PINK_PEAK_DBFS,
            },
        }
        .build_offline()
        .map_err(HistoryPlanError::InvalidWaveform)?;
        Ok(Self {
            loud_prefix,
            shared_body,
        })
    }

    /// Coordinates inside the generated stimulus; not host time or an
    /// assertion that the conditioning route was actually quiet.
    pub fn windows(&self) -> [Range<usize>; 2] {
        let boundary = self.loud_prefix.samples().len();
        [
            0..boundary,
            boundary..boundary + self.shared_body.samples().len(),
        ]
    }

    pub fn render_offline(&self, condition: HistoryCondition) -> Box<[f32]> {
        let [conditioning, body] = self.windows();
        let mut data = vec![0.0; body.end];
        if condition == HistoryCondition::SeededPink {
            data[conditioning].copy_from_slice(self.loud_prefix.samples());
        }
        data[body].copy_from_slice(self.shared_body.samples());
        data.into_boxed_slice()
    }
}
