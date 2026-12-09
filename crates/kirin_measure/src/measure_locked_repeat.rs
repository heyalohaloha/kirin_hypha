//! Non-RT LOCK/REMEASURE condition handoff. No audio authority or host I/O.
use super::{MeasureDocument, MeasureResultAdapter, MeasureRunContext, MeasureTicket};

/// Observed conditions from the existing owner, not copied from the old
/// document by that owner. This can validate but never authorize playback.
pub struct LiveRepeatContext<'a> {
    pub capture: MeasureRunContext,
    pub daw: &'a str,
    pub os: &'a str,
    pub hypha_version: &'a str,
}

/// A disabled repeat action has a structured reason, not a hidden failure.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum LockedRepeatBlock {
    NoCompleteReference,
    StaleSelection,
    HostChanged,
    PairChanged,
    AudioConfigurationChanged,
    SourceOrPlanChanged,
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
    /// The complete reference can be offered alongside a partial result,
    /// but does not replace the partial display or its export.
    pub fn locked_repeat_baseline(&self) -> Option<MeasureTicket> {
        self.current_result_ticket()?;
        self.owner.complete_reference().map(|(ticket, _)| ticket)
    }

    /// Inspect the same exact repeat rule used for dispatch without changing
    /// a display, an open save chooser, or the currently selected result.
    pub fn check_locked_repeat(
        &self,
        previous: MeasureTicket,
        observed: &LiveRepeatContext<'_>,
    ) -> Result<(), LockedRepeatBlock> {
        self.repeat_reference(previous, observed).map(|_| ())
    }

    fn repeat_reference(
        &self,
        previous: MeasureTicket,
        observed: &LiveRepeatContext<'_>,
    ) -> Result<&MeasureDocument, LockedRepeatBlock> {
        self.current_result_ticket()
            .ok_or(LockedRepeatBlock::NoCompleteReference)?;
        let (reference, doc) = self
            .owner
            .complete_reference()
            .ok_or(LockedRepeatBlock::NoCompleteReference)?;
        if reference != previous {
            return Err(LockedRepeatBlock::StaleSelection);
        }
        let live = &observed.capture;
        if observed.daw != doc.daw
            || observed.os != doc.os
            || observed.hypha_version != doc.hypha_version
            || live.wrapper != doc.wrapper
        {
            return Err(LockedRepeatBlock::HostChanged);
        }
        if live.project_hash != doc.project_hash
            || live.pre_instance_id != doc.pre_instance_id
            || live.post_instance_id != doc.post_instance_id
        {
            return Err(LockedRepeatBlock::PairChanged);
        }
        if live.sample_rate_hz != doc.sample_rate_hz || live.buffer_frames != doc.buffer_frames {
            return Err(LockedRepeatBlock::AudioConfigurationChanged);
        }
        if !live.same_capture(doc) {
            return Err(LockedRepeatBlock::SourceOrPlanChanged);
        }
        Ok(doc)
    }

    /// Begin an exact repeat only for the reference currently offered and
    /// while live conditions still agree. Manual work uses begin().
    pub fn begin_locked_repeat(
        &mut self,
        previous: MeasureTicket,
        observed: LiveRepeatContext<'_>,
    ) -> Option<MeasureTicket> {
        let doc = self.repeat_reference(previous, &observed).ok()?;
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
    use super::super::{RunState, Update, WorkerEvent};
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
    #[test]
    fn disabled_repeat_has_specific_reason_without_changing_selection_or_export() {
        let (context, doc) = fixture();
        let mut adapter = MeasureResultAdapter::new().unwrap();
        let first = adapter.begin(context.clone()).unwrap();
        let live = |capture| LiveRepeatContext {
            capture,
            daw: &doc.daw,
            os: &doc.os,
            hypha_version: &doc.hypha_version,
        };
        assert_eq!(
            adapter.check_locked_repeat(first, &live(context.clone())),
            Err(LockedRepeatBlock::NoCompleteReference)
        );
        let active = adapter.begin(context.clone()).unwrap();
        assert_eq!(
            adapter.deliver(WorkerEvent::Complete {
                ticket: active,
                document: Box::new(doc.clone())
            }),
            Update::Applied
        );
        let export = adapter.prepare_export().unwrap();
        assert_eq!(
            adapter.check_locked_repeat(first, &live(context.clone())),
            Err(LockedRepeatBlock::StaleSelection)
        );
        let mut moved = context.clone();
        moved.project_hash = "other-project".into();
        assert_eq!(
            adapter.check_locked_repeat(active, &live(moved)),
            Err(LockedRepeatBlock::PairChanged)
        );
        let mut resized = context.clone();
        resized.buffer_frames /= 2;
        assert_eq!(
            adapter.check_locked_repeat(active, &live(resized)),
            Err(LockedRepeatBlock::AudioConfigurationChanged)
        );
        let mut edited = context.clone();
        edited.plan.duration_samples += 1;
        assert_eq!(
            adapter.check_locked_repeat(active, &live(edited)),
            Err(LockedRepeatBlock::SourceOrPlanChanged)
        );
        let mut wrong_host = live(context.clone());
        wrong_host.daw = "other-host";
        assert_eq!(
            adapter.check_locked_repeat(active, &wrong_host),
            Err(LockedRepeatBlock::HostChanged)
        );
        assert!(adapter.begin_locked_repeat(active, wrong_host).is_none());
        assert_eq!(adapter.check_locked_repeat(active, &live(context)), Ok(()));
        assert_eq!(adapter.state(), RunState::Ready(active));
        assert!(adapter.cancel_export(export));
    }

    #[test]
    fn partial_run_does_not_replace_previous_complete_repeat_reference() {
        use crate::measure_presentation::MeasureState;
        let (context, first_doc) = fixture();
        let mut adapter = MeasureResultAdapter::new().unwrap();
        let first = adapter.begin(context.clone()).unwrap();
        let complete = |ticket, doc| WorkerEvent::Complete {
            ticket,
            document: Box::new(doc),
        };
        assert_eq!(
            adapter.deliver(complete(first, first_doc.clone())),
            Update::Applied
        );

        let mut partial = first_doc.clone();
        partial.measured_at_unix_ms += 1;
        let gap = &mut partial.results[0].curve[1];
        gap.state = MeasureState::NotMeasured;
        gap.value = None;
        gap.spread = None;
        for _ in 0..2 {
            let t = adapter.begin(context.clone()).unwrap();
            assert!(adapter.locked_repeat_baseline().is_none());
            assert_eq!(adapter.request_stop(t), Update::Applied);
            assert_eq!(
                adapter.deliver(WorkerEvent::Stopped {
                    ticket: t,
                    document: Some(Box::new(partial.clone())),
                }),
                Update::Applied
            );
            assert_eq!(adapter.state(), RunState::Partial(t));
            assert_eq!(adapter.current_result().unwrap().document(), &partial);
            assert_eq!(adapter.locked_repeat_baseline(), Some(first));
        }

        let next = adapter
            .begin_locked_repeat(
                first,
                LiveRepeatContext {
                    capture: context,
                    daw: &first_doc.daw,
                    os: &first_doc.os,
                    hypha_version: &first_doc.hypha_version,
                },
            )
            .unwrap();
        let mut next_doc = first_doc.clone();
        next_doc.measured_at_unix_ms += 2;
        next_doc.results[0].value = Some(1.0);
        assert_eq!(
            adapter.deliver(complete(next, next_doc.clone())),
            Update::Applied
        );
        let compared = adapter.current_comparison().unwrap();
        assert_eq!(compared.previous, &first_doc);
        assert_eq!(compared.current, &next_doc);
        assert_eq!(adapter.locked_repeat_baseline(), Some(next));
    }
}
