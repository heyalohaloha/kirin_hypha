//! The single non-RT delivery boundary for the current user-selected Measure
//! run. No DAW integration, thread creation, transport or audio permissions.
use crate::measure_export::{encode_local_json, ExportError};
use std::io;

#[path = "measure_locked_repeat.rs"]
mod locked_repeat;
pub use locked_repeat::{LiveRepeatContext, LockedRepeatBlock};

use super::{
    AcceptedMeasure, MeasureDocument, MeasureResultOwner, MeasureRunContext, MeasureTicket,
    RejectResult, ResultComparison,
};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum RunFailure {
    SourceUnavailable,
    AnalysisFailed,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum RunState {
    Idle,
    Pending(MeasureTicket),
    Stopping(MeasureTicket),
    Partial(MeasureTicket),
    Cancelled(MeasureTicket),
    Failed(MeasureTicket, RunFailure),
    Ready(MeasureTicket),
}

/// An event from the existing analysis owner. Every event carries the ticket
/// issued for that dispatch; ambient/current UI selection is not substituted.
pub enum WorkerEvent {
    Complete {
        ticket: MeasureTicket,
        document: Box<MeasureDocument>,
    },
    Stopped {
        ticket: MeasureTicket,
        document: Option<Box<MeasureDocument>>,
    },
    Failed {
        ticket: MeasureTicket,
        reason: RunFailure,
    },
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Update {
    Applied,
    Stale,
    Rejected(RejectResult),
}

/// A request to save one specific currently accepted result. The token is
/// handed to the local file chooser; it has no path and cannot write by itself.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ExportIntent {
    ticket: MeasureTicket,
    sequence: u64,
}

#[derive(Debug)]
pub enum PrepareExportError {
    NoCurrentResult,
    SequenceExhausted,
    Encode(ExportError),
}

#[derive(Debug)]
pub enum SelectedExportError {
    StaleIntent,
    LocalWrite(io::Error),
}

struct PreparedExport {
    intent: ExportIntent,
    bytes: Vec<u8>,
}

pub struct MeasureResultAdapter {
    owner: MeasureResultOwner,
    state: RunState,
    export_sequence: u64,
    pending_export: Option<PreparedExport>,
    locked_repeat: Option<locked_repeat::RepeatProvenance>,
}

impl MeasureResultAdapter {
    pub fn new() -> Option<Self> {
        Some(Self {
            owner: MeasureResultOwner::new()?,
            state: RunState::Idle,
            export_sequence: 0,
            pending_export: None,
            locked_repeat: None,
        })
    }

    pub fn state(&self) -> RunState {
        self.state
    }

    pub fn begin(&mut self, context: MeasureRunContext) -> Option<MeasureTicket> {
        let ticket = self.owner.begin(context)?;
        self.state = RunState::Pending(ticket);
        self.pending_export = None;
        self.locked_repeat = None;
        Some(ticket)
    }

    pub fn cancel(&mut self, ticket: MeasureTicket) -> Update {
        if !matches!(
            self.state,
            RunState::Pending(current) | RunState::Stopping(current) if current == ticket
        ) || !self.owner.cancel(ticket)
        {
            return Update::Stale;
        }
        self.state = RunState::Cancelled(ticket);
        Update::Applied
    }

    /// Only records a stop pending at the non-RT owner. The caller must
    /// independently dispatch Stop and may deliver the partial once stopped.
    pub fn request_stop(&mut self, ticket: MeasureTicket) -> Update {
        if self.state != RunState::Pending(ticket) {
            return Update::Stale;
        }
        self.state = RunState::Stopping(ticket);
        Update::Applied
    }

    pub fn deliver(&mut self, event: WorkerEvent) -> Update {
        let allowed = match &event {
            WorkerEvent::Complete { ticket, .. } => self.state == RunState::Pending(*ticket),
            WorkerEvent::Stopped { ticket, .. } => self.state == RunState::Stopping(*ticket),
            WorkerEvent::Failed { ticket, .. } => matches!(
                self.state, RunState::Pending(current) | RunState::Stopping(current) if current == *ticket
            ),
        };
        if !allowed {
            return Update::Stale;
        }
        let result_document = match &event {
            WorkerEvent::Complete { document, .. } => Some(document.as_ref()),
            WorkerEvent::Stopped { document, .. } => document.as_deref(),
            WorkerEvent::Failed { .. } => None,
        };
        if self
            .locked_repeat
            .as_ref()
            .zip(result_document)
            .is_some_and(|(lock, document)| !lock.matches_result(document))
        {
            return Update::Rejected(RejectResult::ContextMismatch);
        }
        match event {
            WorkerEvent::Complete { ticket, document } => {
                match self.owner.accept(ticket, *document) {
                    Ok(()) => {
                        self.state = RunState::Ready(ticket);
                        Update::Applied
                    }
                    Err(error) => Update::Rejected(error),
                }
            }
            WorkerEvent::Stopped { ticket, document } => {
                let Some(document) = document else {
                    return self.cancel(ticket);
                };
                match self.owner.accept_partial(ticket, *document) {
                    Ok(()) => {
                        self.state = RunState::Partial(ticket);
                        Update::Applied
                    }
                    Err(error) => Update::Rejected(error),
                }
            }
            WorkerEvent::Failed { ticket, reason } => {
                if !self.owner.cancel(ticket) {
                    return Update::Stale;
                }
                self.state = RunState::Failed(ticket, reason);
                Update::Applied
            }
        }
    }

    fn current_result_ticket(&self) -> Option<MeasureTicket> {
        match self.state {
            RunState::Ready(ticket) | RunState::Partial(ticket) => Some(ticket),
            _ => None,
        }
    }

    /// Convenience for consumers that only need to know if export is possible.
    pub fn prepare_export(&mut self) -> Option<ExportIntent> {
        self.prepare_export_checked().ok()
    }

    /// Prepare bounded, final bytes before opening the local file chooser.
    /// A later chooser supersedes the prior one, not just its filename.
    pub fn prepare_export_checked(&mut self) -> Result<ExportIntent, PrepareExportError> {
        let ticket = self
            .current_result_ticket()
            .ok_or(PrepareExportError::NoCurrentResult)?;
        let result = self
            .owner
            .result(ticket)
            .ok_or(PrepareExportError::NoCurrentResult)?;
        let sequence = self
            .export_sequence
            .checked_add(1)
            .ok_or(PrepareExportError::SequenceExhausted)?;
        self.pending_export = None;
        let bytes = encode_local_json(result.document()).map_err(PrepareExportError::Encode)?;
        self.export_sequence = sequence;
        let intent = ExportIntent { ticket, sequence };
        self.pending_export = Some(PreparedExport { intent, bytes });
        Ok(intent)
    }

    fn pending_export_intent(&self) -> Option<ExportIntent> {
        self.pending_export.as_ref().map(|prepared| prepared.intent)
    }

    pub fn cancel_export(&mut self, intent: ExportIntent) -> bool {
        if self.pending_export_intent() != Some(intent) {
            return false;
        }
        self.pending_export = None;
        true
    }

    /// Commit the prepared bytes once while their measurement is current.
    /// The caller must not open the chosen destination before this callback
    /// and owns atomic local file creation.
    pub fn write_selected_export(
        &mut self,
        intent: ExportIntent,
        local_writer: impl FnOnce(&[u8]) -> io::Result<()>,
    ) -> Result<(), SelectedExportError> {
        if self.current_result_ticket() != Some(intent.ticket)
            || self.pending_export_intent() != Some(intent)
        {
            return Err(SelectedExportError::StaleIntent);
        }
        let prepared = self
            .pending_export
            .take()
            .ok_or(SelectedExportError::StaleIntent)?;
        local_writer(&prepared.bytes).map_err(SelectedExportError::LocalWrite)
    }

    pub fn current_comparison(&self) -> Option<ResultComparison<'_>> {
        let RunState::Ready(ticket) = self.state else {
            return None;
        };
        self.owner.comparison(ticket)
    }

    /// While a new run is pending, failed, or cancelled, its current view
    /// cannot inherit the previously accepted result or enable its export.
    pub fn current_result(&self) -> Option<AcceptedMeasure<'_>> {
        self.owner.result(self.current_result_ticket()?)
    }
}

#[cfg(test)]
mod tests {
    use super::super::tests::fixture;
    use super::*;
    use crate::measure_export::read_local_json;

    #[test]
    fn stale_completion_or_failure_cannot_replace_active_presentation() {
        let (context, doc) = fixture();
        let complete = |ticket| WorkerEvent::Complete {
            ticket,
            document: Box::new(doc.clone()),
        };
        let mut adapter = MeasureResultAdapter::new().unwrap();
        assert_eq!(adapter.state(), RunState::Idle);
        let first = adapter.begin(context.clone()).unwrap();
        assert_eq!(adapter.deliver(complete(first)), Update::Applied);
        assert!(adapter.current_result().is_some());
        let second = adapter.begin(context.clone()).unwrap();
        assert_eq!(adapter.state(), RunState::Pending(second));
        assert!(adapter.current_result().is_none());
        assert_eq!(adapter.deliver(complete(first)), Update::Stale);
        assert_eq!(
            adapter.deliver(WorkerEvent::Failed {
                ticket: first,
                reason: RunFailure::AnalysisFailed,
            }),
            Update::Stale
        );

        let mut wrong = doc.clone();
        wrong.post_instance_id = "12345678-1234-4000-8000-000000000003".into();
        assert_eq!(
            adapter.deliver(WorkerEvent::Complete {
                ticket: second,
                document: Box::new(wrong)
            }),
            Update::Rejected(RejectResult::ContextMismatch)
        );
        assert_eq!(adapter.state(), RunState::Pending(second));
        assert!(adapter.current_result().is_none());
        assert_eq!(adapter.cancel(second), Update::Applied);
        assert_eq!(adapter.deliver(complete(second)), Update::Stale);
        assert_eq!(adapter.state(), RunState::Cancelled(second));

        let third = adapter.begin(context.clone()).unwrap();
        assert_eq!(
            adapter.deliver(WorkerEvent::Failed {
                ticket: third,
                reason: RunFailure::SourceUnavailable,
            }),
            Update::Applied
        );
        assert_eq!(
            adapter.state(),
            RunState::Failed(third, RunFailure::SourceUnavailable)
        );
        assert!(adapter.current_result().is_none());
        assert_eq!(adapter.deliver(complete(third)), Update::Stale);

        let fourth = adapter.begin(context).unwrap();
        assert_eq!(adapter.deliver(complete(fourth)), Update::Applied);
        let accepted = adapter.current_result().unwrap();
        let mut json = Vec::new();
        accepted.write_local_json(&mut json).unwrap();
        assert_eq!(read_local_json(json.as_slice()).unwrap(), doc);
        assert_eq!(adapter.cancel(fourth), Update::Stale);
    }

    #[test]
    fn an_acknowledged_stop_preserves_only_that_runs_partial_points() {
        use crate::measure_presentation::MeasureState;
        let (context, doc) = fixture();
        let mut partial = doc.clone();
        let gap = &mut partial.results[0].curve[1];
        gap.state = MeasureState::NotMeasured;
        gap.value = None;
        gap.spread = None;
        let mut adapter = MeasureResultAdapter::new().unwrap();
        let old = adapter.begin(context.clone()).unwrap();
        let active = adapter.begin(context.clone()).unwrap();
        let stopped = |ticket, document: &MeasureDocument| WorkerEvent::Stopped {
            ticket,
            document: Some(Box::new(document.clone())),
        };
        assert_eq!(adapter.deliver(stopped(active, &partial)), Update::Stale);
        assert_eq!(adapter.request_stop(old), Update::Stale);
        assert_eq!(adapter.request_stop(active), Update::Applied);
        assert_eq!(adapter.state(), RunState::Stopping(active));
        assert!(adapter.current_result().is_none());
        assert!(adapter.prepare_export().is_none());
        assert_eq!(adapter.deliver(stopped(old, &partial)), Update::Stale);
        assert_eq!(
            adapter.deliver(WorkerEvent::Complete {
                ticket: active,
                document: Box::new(doc.clone()),
            }),
            Update::Stale
        );
        assert_eq!(
            adapter.deliver(stopped(active, &doc)),
            Update::Rejected(RejectResult::InvalidDocument)
        );
        assert_eq!(adapter.deliver(stopped(active, &partial)), Update::Applied);
        assert_eq!(adapter.state(), RunState::Partial(active));
        let result = adapter.current_result().unwrap();
        assert_eq!(result.document(), &partial);
        let curve = result.curve_by_id("response").unwrap().unwrap();
        assert_eq!(
            (curve.coverage().evaluated, curve.coverage().planned),
            (1, 2)
        );
        assert!(adapter.current_comparison().is_none());
        let intent = adapter.prepare_export().unwrap();
        adapter
            .write_selected_export(intent, |bytes| {
                assert_eq!(read_local_json(bytes).unwrap(), partial);
                Ok(())
            })
            .unwrap();
        assert_eq!(adapter.deliver(stopped(active, &partial)), Update::Stale);

        let next = adapter.begin(context).unwrap();
        assert_eq!(adapter.request_stop(next), Update::Applied);
        assert_eq!(
            adapter.deliver(WorkerEvent::Stopped {
                ticket: next,
                document: None
            }),
            Update::Applied
        );
        assert_eq!(adapter.state(), RunState::Cancelled(next));
        assert!(adapter.current_result().is_none());
        assert!(adapter.prepare_export().is_none());
    }

    #[test]
    fn oversized_result_is_displayable_but_never_opens_a_save_chooser() {
        use crate::measure_export::MAX_LOCAL_JSON_BYTES;
        let (context, mut doc) = fixture();
        doc.condition_name = "x".repeat(MAX_LOCAL_JSON_BYTES + 1);
        let mut adapter = MeasureResultAdapter::new().unwrap();
        assert!(matches!(
            adapter.prepare_export_checked(),
            Err(PrepareExportError::NoCurrentResult)
        ));
        let ticket = adapter.begin(context).unwrap();
        assert_eq!(
            adapter.deliver(WorkerEvent::Complete {
                ticket,
                document: Box::new(doc)
            }),
            Update::Applied
        );
        assert!(adapter
            .current_result()
            .unwrap()
            .curve_by_id("response")
            .unwrap()
            .is_some());
        assert!(matches!(
            adapter.prepare_export_checked(),
            Err(PrepareExportError::Encode(ExportError::TooLarge))
        ));
        assert!(adapter.pending_export_intent().is_none());
        assert_eq!(adapter.state(), RunState::Ready(ticket));
    }

    #[test]
    fn export_rechecks_the_selected_ticket_before_opening_any_destination() {
        let (context, first_doc) = fixture();
        let mut next_doc = first_doc.clone();
        next_doc.measured_at_unix_ms += 1;
        let mut adapter = MeasureResultAdapter::new().unwrap();
        let first = adapter.begin(context.clone()).unwrap();
        assert!(adapter.prepare_export().is_none());
        adapter.deliver(WorkerEvent::Complete {
            ticket: first,
            document: Box::new(first_doc),
        });
        let old_dialog = adapter.prepare_export().unwrap();
        let second = adapter.begin(context).unwrap();
        assert!(matches!(
            adapter.write_selected_export(old_dialog, |_| panic!("stale export wrote")),
            Err(SelectedExportError::StaleIntent)
        ));
        adapter.deliver(WorkerEvent::Complete {
            ticket: second,
            document: Box::new(next_doc.clone()),
        });

        let replaced = adapter.prepare_export().unwrap();
        let cancelled = adapter.prepare_export().unwrap();
        assert!(matches!(
            adapter.write_selected_export(replaced, |_| panic!("replaced export wrote")),
            Err(SelectedExportError::StaleIntent)
        ));
        assert!(adapter.cancel_export(cancelled));
        assert!(matches!(
            adapter.write_selected_export(cancelled, |_| panic!("cancelled export wrote")),
            Err(SelectedExportError::StaleIntent)
        ));

        let failed = adapter.prepare_export().unwrap();
        assert!(matches!(
            adapter.write_selected_export(failed, |_| Err(io::Error::new(
                io::ErrorKind::PermissionDenied,
                "fixture"
            ))),
            Err(SelectedExportError::LocalWrite(_))
        ));
        assert!(matches!(
            adapter.write_selected_export(failed, |_| panic!("replayed export wrote")),
            Err(SelectedExportError::StaleIntent)
        ));
        let selected = adapter.prepare_export().unwrap();
        adapter
            .write_selected_export(selected, |bytes| {
                assert_eq!(read_local_json(bytes).unwrap(), next_doc);
                Ok(())
            })
            .unwrap();
        assert!(matches!(
            adapter.write_selected_export(selected, |_| panic!("duplicate export wrote")),
            Err(SelectedExportError::StaleIntent)
        ));
    }
}
