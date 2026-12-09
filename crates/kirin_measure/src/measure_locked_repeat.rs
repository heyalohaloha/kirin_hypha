//! Non-RT LOCK/REMEASURE condition handoff. No audio authority or host I/O.
use super::{MeasureDocument, MeasureResultAdapter, MeasureRunContext, MeasureTicket, RunState};

/// Observed conditions from the existing owner, not copied from the old
/// document by that owner. This can validate but never authorize playback.
pub struct LiveRepeatContext<'a> {
    pub capture: MeasureRunContext,
    pub daw: &'a str,
    pub os: &'a str,
    pub hypha_version: &'a str,
}

pub(super) struct RepeatProvenance {
    daw: String,
    os: String,
    hypha_version: String,
    condition_name: String,
    previous_time_ms: u64,
}

impl RepeatProvenance {
    pub(super) fn matches_result(&self, result: &MeasureDocument) -> bool {
        self.daw == result.daw
            && self.os == result.os
            && self.hypha_version == result.hypha_version
            && self.condition_name == result.condition_name
            && self.previous_time_ms < result.measured_at_unix_ms
    }
}

impl MeasureResultAdapter {
    /// Begin an exact repeat only while the chosen complete result is still
    /// current and live conditions still agree. Manual work uses begin().
    pub fn begin_locked_repeat(
        &mut self,
        previous: MeasureTicket,
        observed: LiveRepeatContext<'_>,
    ) -> Option<MeasureTicket> {
        if self.state != RunState::Ready(previous) {
            return None;
        }
        let accepted = self.owner.result(previous)?;
        let doc = accepted.document();
        if !observed.capture.same_capture(doc)
            || observed.daw != doc.daw
            || observed.os != doc.os
            || observed.hypha_version != doc.hypha_version
        {
            return None;
        }
        let provenance = RepeatProvenance {
            daw: doc.daw.clone(),
            os: doc.os.clone(),
            hypha_version: doc.hypha_version.clone(),
            condition_name: doc.condition_name.clone(),
            previous_time_ms: doc.measured_at_unix_ms,
        };
        let ticket = self.begin(observed.capture)?;
        self.locked_repeat = Some(provenance);
        Some(ticket)
    }
}

#[cfg(test)]
mod tests {
    use super::super::super::{tests::fixture, RejectResult};
    use super::super::{Update, WorkerEvent};
    use super::*;

    #[test]
    fn exact_repeat_cannot_silently_change_plan_route_or_provenance() {
        let (context, mut doc) = fixture();
        doc.condition_name = "reference setting".into();
        let mut adapter = MeasureResultAdapter::new().unwrap();
        let complete = |ticket, document: MeasureDocument| WorkerEvent::Complete {
            ticket,
            document: Box::new(document),
        };
        let initial = adapter.begin(context.clone()).unwrap();
        assert_eq!(
            adapter.deliver(complete(initial, doc.clone())),
            Update::Applied
        );
        let observed = |capture| LiveRepeatContext {
            capture,
            daw: &doc.daw,
            os: &doc.os,
            hypha_version: &doc.hypha_version,
        };
        let mut different = context.clone();
        different.buffer_frames /= 2;
        assert!(adapter
            .begin_locked_repeat(initial, observed(different))
            .is_none());
        let mut different = context.clone();
        different.plan.repeats += 1;
        assert!(adapter
            .begin_locked_repeat(initial, observed(different))
            .is_none());
        let mut other_host = observed(context.clone());
        other_host.daw = "other host";
        assert!(adapter.begin_locked_repeat(initial, other_host).is_none());
        assert_eq!(adapter.state(), RunState::Ready(initial));

        let replay = adapter
            .begin_locked_repeat(initial, observed(context))
            .unwrap();
        assert_ne!(initial, replay);
        assert_eq!(
            adapter.deliver(complete(replay, doc.clone())),
            Update::Rejected(RejectResult::ContextMismatch)
        );
        let mut changed = doc.clone();
        changed.measured_at_unix_ms += 1;
        changed.condition_name.clear();
        assert_eq!(
            adapter.deliver(complete(replay, changed)),
            Update::Rejected(RejectResult::ContextMismatch)
        );
        let mut measured = doc.clone();
        measured.measured_at_unix_ms += 1;
        measured.results[0].value = Some(1.0);
        assert_eq!(
            adapter.deliver(complete(replay, measured.clone())),
            Update::Applied
        );
        assert_eq!(adapter.current_result().unwrap().document(), &measured);
        assert_eq!(adapter.current_comparison().unwrap().previous, &doc);
    }
}
