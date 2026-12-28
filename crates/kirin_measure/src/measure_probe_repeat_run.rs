//! Non-RT issue and receipt of three distinct trials after a real safety run.
use super::ProbeRunBinding;
use crate::measure_probe_gate::qualification::ApprovedProbeRoute;
use crate::measure_probe_stages::{ProbeStages, StageState};
use crate::measure_probe_write::WrittenProbeSpan;
use std::num::NonZeroU64;

/// An issued repeat belongs to one owner ticket and one separate callback preparation.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ProbeRepeatMark {
    safety: ProbeRunBinding,
    callback: ProbeRunBinding,
    capture_id: NonZeroU64,
}

impl ProbeRepeatMark {
    pub fn for_run(self, safety: ProbeRunBinding) -> Option<ProbeRunBinding> {
        (self.safety == safety).then_some(self.callback)
    }

    pub fn capture_id(self) -> NonZeroU64 {
        self.capture_id
    }
}

/// A distinct repeat whose independent stage verdict and real PRE write match.
pub struct AcceptedProbeRepeat(ProbeRepeatMark);

impl AcceptedProbeRepeat {
    pub fn matches(&self, mark: ProbeRepeatMark) -> bool {
        self.0 == mark
    }
}

pub struct ProbeRepeatSeries {
    safety: ProbeRunBinding,
    active: Option<ProbeRepeatMark>,
    last_capture: Option<NonZeroU64>,
    measured: u8,
    retired: bool,
}

impl ProbeRepeatSeries {
    /// No repeat can be queued only because the safe test signal was emitted.
    /// The safety stage must have independently concluded and the route must
    /// still have the same strong admission.
    pub fn after_safety(
        safety: ProbeRunBinding,
        stages: &ProbeStages,
        admission: &ApprovedProbeRoute,
    ) -> Option<Self> {
        if stages.completed_trial() != Some(safety.trial())
            || !admission.covers_route(safety.trial().route)
        {
            return None;
        }
        Some(Self {
            safety,
            active: None,
            last_capture: None,
            measured: 0,
            retired: false,
        })
    }

    /// Allocates a fresh preparation, not a new authorization to emit.
    pub fn prepare_next(
        &mut self,
        capture_id: NonZeroU64,
    ) -> Option<(ProbeStages, ProbeRepeatMark)> {
        if self.retired
            || self.active.is_some()
            || self.measured >= 3
            || self.last_capture.is_some_and(|prior| capture_id <= prior)
        {
            return None;
        }
        let (stages, trial) = ProbeStages::prepare_single_repeat(self.safety.trial())?;
        let mark = ProbeRepeatMark {
            safety: self.safety,
            callback: ProbeRunBinding::new(self.safety.ticket(), trial),
            capture_id,
        };
        self.active = Some(mark);
        self.last_capture = Some(capture_id);
        Some((stages, mark))
    }

    /// A completed safe repeat and its own written PRE span, not the pilot's,
    /// advances the series. The POST worker must still observe the capture.
    pub fn accept_repeat(
        &mut self,
        mark: ProbeRepeatMark,
        stages: &ProbeStages,
        written: &WrittenProbeSpan,
    ) -> Option<AcceptedProbeRepeat> {
        if self.retired
            || self.active != Some(mark)
            || !stages.completed_repeat(mark.callback.trial())
            || stages.state() != StageState::Complete
            || written.trial() != mark.callback.trial()
        {
            return None;
        }
        self.active = None;
        self.measured += 1;
        Some(AcceptedProbeRepeat(mark))
    }

    pub fn retire(&mut self) {
        self.active = None;
        self.retired = true;
    }
}
