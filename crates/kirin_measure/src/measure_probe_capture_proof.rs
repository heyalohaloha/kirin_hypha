//! Same-run non-RT validation shared by development and production consumers.
use super::ProbeRenderClock;

#[path = "measure_probe_repeat_run.rs"]
mod repeats;
use crate::{
    measure_probe_stages::Trial, measure_probe_write::WrittenProbeSpan,
    measure_result_owner::MeasureTicket,
};
pub use repeats::{AcceptedProbeRepeat, ProbeRepeatMark, ProbeRepeatSeries};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ProbeRunBinding {
    trial: Trial,
    ticket: MeasureTicket,
}

impl ProbeRunBinding {
    pub fn new(ticket: MeasureTicket, trial: Trial) -> Self {
        Self { trial, ticket }
    }

    pub fn accepts(self, ticket: MeasureTicket, trial: Trial) -> bool {
        self.ticket == ticket && self.trial == trial
    }

    pub fn trial(self) -> Trial {
        self.trial
    }

    pub fn ticket(self) -> MeasureTicket {
        self.ticket
    }
}

pub struct ProbeSpanExpectation {
    pub binding: ProbeRunBinding,
    pub prior: Option<(ProbeRenderClock, i64)>,
    pub frame_count: usize,
    pub program_digest: [u8; 32],
}

fn same_clock(a: ProbeRenderClock, b: ProbeRenderClock) -> bool {
    a.source == b.source && a.clock_id == b.clock_id && a.epoch == b.epoch
}

impl ProbeSpanExpectation {
    /// A real PRE span can locate the sweep only inside this POST capture's clock.
    /// Missing or differently bound captures cannot seed a pilot or a measurement.
    pub fn pre_offset(
        &self,
        emitted: &WrittenProbeSpan,
        post_start: ProbeRenderClock,
    ) -> Option<usize> {
        let (pre_start, pre_end) = emitted.range();
        let frame_count = i64::try_from(self.frame_count).ok()?;
        if frame_count == 0
            || emitted.trial() != self.binding.trial
            || !same_clock(pre_start, post_start)
            || self.prior.is_some_and(|(prior, end)| {
                !same_clock(pre_start, prior) || pre_start.position < end
            })
            || pre_end.checked_sub(pre_start.position) != Some(frame_count)
            || !emitted.matches_program_digest(self.program_digest)
        {
            return None;
        }
        usize::try_from(pre_start.position.checked_sub(post_start.position)?).ok()
    }
}
