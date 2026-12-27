//! L02 internal AUTO recipe requirements; never a measurement, stimulus or permission.
use crate::measure_auto_inventory::AutoItem;
use crate::measure_export::SignalKind;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum LowBandTask {
    DelayAndPreRinging,
    LowHarmonics,
    UpperBandModulation,
    GainTransition,
    StereoAndMono,
    WaveformBias,
    PerceptualDifference,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum LowBandEvidence {
    AlignedComplexResponseAndImpulse,
    CoherentFundamentalAndHarmonicFloor,
    LowOnlyHighOnlyAndBothWithWholeCycles,
    SameLevelToneStepsAndCoveredCycleWindow,
    SameBandSameWindowStereo,
    UnfilteredWholeCycleWaveform,
    CalibratedAlignedSeparatedExcitation,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct LowBandRequirement {
    pub task: LowBandTask,
    pub evidence: LowBandEvidence,
    /// Family for an existing compatible single recipe, not a new v1 row.
    pub candidate: Option<(AutoItem, SignalKind)>,
}

pub const LOW_BAND_REQUIREMENTS: [LowBandRequirement; 7] = [
    LowBandRequirement {
        task: LowBandTask::DelayAndPreRinging,
        evidence: LowBandEvidence::AlignedComplexResponseAndImpulse,
        candidate: Some((AutoItem::FrequencyLevel, SignalKind::Sweep)),
    },
    LowBandRequirement {
        task: LowBandTask::LowHarmonics,
        evidence: LowBandEvidence::CoherentFundamentalAndHarmonicFloor,
        candidate: Some((AutoItem::Distortion, SignalKind::Sine)),
    },
    LowBandRequirement {
        task: LowBandTask::UpperBandModulation,
        evidence: LowBandEvidence::LowOnlyHighOnlyAndBothWithWholeCycles,
        // A single ordinary SIGNAL recipe cannot supply three controls.
        candidate: None,
    },
    LowBandRequirement {
        task: LowBandTask::GainTransition,
        evidence: LowBandEvidence::SameLevelToneStepsAndCoveredCycleWindow,
        candidate: Some((AutoItem::AttackAndRelease, SignalKind::Steps)),
    },
    LowBandRequirement {
        task: LowBandTask::StereoAndMono,
        evidence: LowBandEvidence::SameBandSameWindowStereo,
        candidate: Some((AutoItem::Stereo, SignalKind::Pink)),
    },
    LowBandRequirement {
        task: LowBandTask::WaveformBias,
        evidence: LowBandEvidence::UnfilteredWholeCycleWaveform,
        candidate: Some((AutoItem::Distortion, SignalKind::Sine)),
    },
    LowBandRequirement {
        task: LowBandTask::PerceptualDifference,
        evidence: LowBandEvidence::CalibratedAlignedSeparatedExcitation,
        // Current stationary whole-signal loudness is not partial loudness.
        candidate: None,
    },
];

pub(crate) fn matched_requirements(
    family: AutoItem,
    shape: Option<SignalKind>,
) -> impl Iterator<Item = LowBandRequirement> {
    LOW_BAND_REQUIREMENTS
        .into_iter()
        .filter(move |requirement| {
            requirement.candidate.is_some_and(|(item, signal)| {
                (item == family
                    || (item == AutoItem::FrequencyLevel
                        && matches!(family, AutoItem::PhaseAndGroupDelay | AutoItem::Impulse)))
                    && shape == Some(signal)
            })
        })
}
