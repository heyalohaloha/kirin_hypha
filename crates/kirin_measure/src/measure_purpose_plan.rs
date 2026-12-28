//! Choose a stimulus for the observation, never for its availability alone.
//! This non-RT boundary cannot grant route permission or start the host.
use std::num::NonZeroU8;

#[path = "measure_purpose_alias.rs"]
pub mod alias;
#[path = "measure_purpose_burst.rs"]
pub mod burst;
#[path = "measure_purpose_history.rs"]
pub mod history;
#[path = "measure_purpose_imd.rs"]
pub mod imd;
#[path = "measure_purpose_peak.rs"]
pub mod peak;
#[path = "measure_purpose_stereo.rs"]
pub mod stereo;
#[path = "measure_purpose_time.rs"]
pub mod time;

use crate::measure_probe_signal::{Probe, ProbeError, ProbePlan, ProbeTable};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum MeasurementPurpose {
    FrequencyResponse,
    StaticTransfer,
    HarmonicAtTone,
    PinkBandTrend,
    BaselineWithoutEmission,
    PilotOnlyDelay,
    TwoToneIntermodulation,
    BurstResponse,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum RequiredObservation {
    SynchronizedSweep,
    SettledEachStep,
    CoherentTone,
    MatchedSeedAndWindow,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PurposePlanError {
    NoEmissionRequired,
    NoSupportedStimulus,
    WrongStimulus,
    MissingSync,
    InsufficientRepeats,
    DegenerateSteps,
    NonCoherentTone,
    InvalidCeiling,
    ExceedsCeiling,
    InvalidWaveform(ProbeError),
}

/// Sample data and evidence requirements only. An authorized processor
/// would still need exact pair, separate mute proof, and a new user request.
pub struct PreparedPurposePlan<'a> {
    pub recipe: ProbePlan<'a>,
    pub peak_ceiling_dbfs: f64,
    pub purpose: MeasurementPurpose,
    pub observation: RequiredObservation,
    pub repeats: NonZeroU8,
    pub table: ProbeTable,
}

/// Dispatch for the existing single-table Probe family. Two-tone uses
/// the separate imd::ImdDesignRecipe path; burst uses burst::TimeBurstPlan.
/// Neither is substituted into an existing v1 stimulus.
pub fn prepare_for_purpose<'a>(
    purpose: MeasurementPurpose,
    plan: ProbePlan<'a>,
    repeats: NonZeroU8,
    peak_ceiling_dbfs: f64,
) -> Result<PreparedPurposePlan<'a>, PurposePlanError> {
    use MeasurementPurpose as Purpose;
    use PurposePlanError as Error;

    let observation = match (purpose, plan.probe) {
        (Purpose::BaselineWithoutEmission, _) => return Err(Error::NoEmissionRequired),
        (Purpose::PilotOnlyDelay | Purpose::TwoToneIntermodulation | Purpose::BurstResponse, _) => {
            return Err(Error::NoSupportedStimulus);
        }
        (Purpose::FrequencyResponse, Probe::Sweep { .. }) => {
            if plan.sync_peak_dbfs.is_none() {
                return Err(Error::MissingSync);
            }
            if repeats.get() < 3 {
                return Err(Error::InsufficientRepeats);
            }
            RequiredObservation::SynchronizedSweep
        }
        (Purpose::StaticTransfer, Probe::Steps { steps, .. }) => {
            let Some(first) = steps.first() else {
                return Err(Error::DegenerateSteps);
            };
            if !steps
                .iter()
                .skip(1)
                .any(|step| step.peak_dbfs != first.peak_dbfs)
            {
                return Err(Error::DegenerateSteps);
            }
            if repeats.get() < 3 {
                return Err(Error::InsufficientRepeats);
            }
            RequiredObservation::SettledEachStep
        }
        (Purpose::HarmonicAtTone, Probe::Sine { hz, frames, .. }) => {
            let cycles = hz * f64::from(frames) / f64::from(plan.rate_hz);
            if !cycles.is_finite() || cycles < 1.0 || (cycles - cycles.round()).abs() > 1e-8 {
                return Err(Error::NonCoherentTone);
            }
            RequiredObservation::CoherentTone
        }
        (Purpose::PinkBandTrend, Probe::Pink { .. }) => RequiredObservation::MatchedSeedAndWindow,
        _ => return Err(Error::WrongStimulus),
    };

    if !(-120.0..=0.0).contains(&peak_ceiling_dbfs) {
        return Err(Error::InvalidCeiling);
    }
    let level_within_ceiling = |level: f64| level.is_finite() && level <= peak_ceiling_dbfs;
    if !plan.sync_peak_dbfs.is_none_or(level_within_ceiling)
        || !match plan.probe {
            Probe::Sine { peak_dbfs, .. }
            | Probe::Sweep { peak_dbfs }
            | Probe::Pink { peak_dbfs, .. } => level_within_ceiling(peak_dbfs),
            Probe::Steps { steps, .. } => steps
                .iter()
                .all(|step| level_within_ceiling(step.peak_dbfs)),
        }
    {
        return Err(Error::ExceedsCeiling);
    }

    Ok(PreparedPurposePlan {
        recipe: plan,
        peak_ceiling_dbfs,
        purpose,
        observation,
        repeats,
        table: plan.build_offline().map_err(Error::InvalidWaveform)?,
    })
}
