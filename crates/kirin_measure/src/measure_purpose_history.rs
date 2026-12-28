//! U28/D01: prepare identical stimuli after two explicitly different histories.
//! No playback or capture control; classify only six separately witnessed takes.

use std::ops::Range;

use crate::{
    measure_export::{PlotEvidence, PlotPoint},
    measure_presentation::{
        repeats::{
            prepare_repeat_point, subtraction_roundoff, RepeatError, RepeatObservation, RepeatUnit,
        },
        MeasureState,
    },
    measure_probe_signal::{Probe, ProbeError, ProbePlan, ProbeTable},
};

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

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum HistoryReadbackError {
    Repeats(RepeatError),
    SharedCaptureOrScope,
    UnsupportedUnit,
}

/// The owner proves both conditioning periods and the identical coherent body
/// for this plan, point and output axis. A missing take never means silence.
/// Within-condition variance takes precedence over a difference of medians.
pub fn read_history_point(
    after_quiet: [RepeatObservation; 3],
    after_pink: [RepeatObservation; 3],
) -> Result<PlotPoint, HistoryReadbackError> {
    let scope = after_quiet[0].scope;
    if after_pink[0].scope != scope
        || after_quiet.iter().any(|q| {
            after_pink
                .iter()
                .any(|p| p.capture_epoch == q.capture_epoch)
        })
    {
        return Err(HistoryReadbackError::SharedCaptureOrScope);
    }
    let limit = match scope.unit {
        RepeatUnit::AmplitudeDb => 0.05,
        RepeatUnit::PhaseDegrees => 0.5,
        RepeatUnit::TimeSamples => return Err(HistoryReadbackError::UnsupportedUnit),
    };
    let quiet = prepare_repeat_point(after_quiet).map_err(HistoryReadbackError::Repeats)?;
    let pink = prepare_repeat_point(after_pink).map_err(HistoryReadbackError::Repeats)?;
    let empty = |state| PlotPoint {
        frequency_hz: scope.frequency_hz,
        value: None,
        spread: None,
        state,
        evidence: None,
    };
    if quiet.state == MeasureState::OutOfRange {
        return Ok(quiet);
    }
    if quiet.state == MeasureState::NotMeasured || pink.state == MeasureState::NotMeasured {
        return Ok(empty(MeasureState::NotMeasured));
    }
    if quiet.state == MeasureState::Varying || pink.state == MeasureState::Varying {
        let values = after_quiet
            .into_iter()
            .chain(after_pink)
            .filter_map(|take| take.value);
        let min = values.clone().fold(f64::INFINITY, f64::min);
        let max = values.fold(f64::NEG_INFINITY, f64::max);
        let spread = max - min;
        if !spread.is_finite() {
            return Err(HistoryReadbackError::Repeats(RepeatError::InvalidValue));
        }
        return Ok(PlotPoint {
            spread: Some(spread),
            evidence: Some(PlotEvidence::Varying { min, max }),
            ..empty(MeasureState::Varying)
        });
    }
    let (Some(after_silence), Some(after_loud)) = (quiet.value, pink.value) else {
        return Ok(empty(MeasureState::NotMeasured));
    };
    let difference = (after_silence - after_loud).abs();
    if !difference.is_finite() {
        return Err(HistoryReadbackError::Repeats(RepeatError::InvalidValue));
    }
    if difference > limit + subtraction_roundoff(after_silence, after_loud, limit) {
        return Ok(PlotPoint {
            evidence: Some(PlotEvidence::History {
                after_silence,
                after_loud,
            }),
            ..empty(MeasureState::History)
        });
    }
    // No history distinction: show one actually observed steady conditioner,
    // not a synthetic average of the two histories.
    Ok(quiet)
}
