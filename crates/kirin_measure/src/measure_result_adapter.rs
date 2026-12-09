//! The single non-RT delivery boundary for the current user-selected Measure
//! run. No DAW integration, thread creation, transport or audio permissions.
use crate::measure_export::{encode_local_json, ExportError};
use std::io;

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
pub enum SelectedExportError {
    StaleIntent,
    Encode(ExportError),
    LocalWrite(io::Error),
}

pub struct MeasureResultAdapter {
    owner: MeasureResultOwner,
    state: RunState,
    export_sequence: u64,
    pending_export: Option<ExportIntent>,
}

impl MeasureResultAdapter {
    pub fn new() -> Option<Self> {
        Some(Self {
            owner: MeasureResultOwner::new()?,
            state: RunState::Idle,
            export_sequence: 0,
            pending_export: None,
        })
    }

    pub fn state(&self) -> RunState {
        self.state
    }

    pub fn begin(&mut self, context: MeasureRunContext) -> Option<MeasureTicket> {
        let ticket = self.owner.begin(context)?;
        self.state = RunState::Pending(ticket);
        self.pending_export = None;
        Some(ticket)
    }

    pub fn cancel(&mut self, ticket: MeasureTicket) -> Update {
        if self.state != RunState::Pending(ticket) || !self.owner.cancel(ticket) {
            return Update::Stale;
        }
        self.state = RunState::Cancelled(ticket);
        Update::Applied
    }

    pub fn deliver(&mut self, event: WorkerEvent) -> Update {
        let ticket = match &event {
            WorkerEvent::Complete { ticket, .. } | WorkerEvent::Failed { ticket, .. } => *ticket,
        };
        if self.state != RunState::Pending(ticket) {
            return Update::Stale;
        }
        match event {
            WorkerEvent::Complete { document, .. } => match self.owner.accept(ticket, *document) {
                Ok(()) => {
                    self.state = RunState::Ready(ticket);
                    Update::Applied
                }
                Err(error) => Update::Rejected(error),
            },
            WorkerEvent::Failed { reason, .. } => {
                if !self.owner.cancel(ticket) {
                    return Update::Stale;
                }
                self.state = RunState::Failed(ticket, reason);
                Update::Applied
            }
        }
    }

    /// Caller invokes this only when opening the user-selected local export
    /// flow. A later chooser supersedes this token, not just its filename.
    pub fn prepare_export(&mut self) -> Option<ExportIntent> {
        let RunState::Ready(ticket) = self.state else {
            return None;
        };
        self.owner.result(ticket)?;
        let sequence = self.export_sequence.checked_add(1)?;
        self.export_sequence = sequence;
        let intent = ExportIntent { ticket, sequence };
        self.pending_export = Some(intent);
        Some(intent)
    }

    pub fn cancel_export(&mut self, intent: ExportIntent) -> bool {
        if self.pending_export != Some(intent) {
            return false;
        }
        self.pending_export = None;
        true
    }

    /// Commit a chooser reply once, only while its result is still current.
    /// The selected destination must not be opened by the caller before
    /// this callback. Invalid, replayed or oversized output never invokes it.
    /// The callback owns atomic local file creation, not this adapter.
    pub fn write_selected_export(
        &mut self,
        intent: ExportIntent,
        local_writer: impl FnOnce(&[u8]) -> io::Result<()>,
    ) -> Result<(), SelectedExportError> {
        if self.state != RunState::Ready(intent.ticket) || self.pending_export != Some(intent) {
            return Err(SelectedExportError::StaleIntent);
        }
        self.pending_export = None;
        let result = self
            .owner
            .result(intent.ticket)
            .ok_or(SelectedExportError::StaleIntent)?;
        let bytes = encode_local_json(result.document()).map_err(SelectedExportError::Encode)?;
        local_writer(&bytes).map_err(SelectedExportError::LocalWrite)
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
        let RunState::Ready(ticket) = self.state else {
            return None;
        };
        self.owner.result(ticket)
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
