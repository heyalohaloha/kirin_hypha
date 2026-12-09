//! The single non-RT delivery boundary for the current user-selected Measure
//! run. No DAW integration, thread creation, transport or audio permissions.
use super::{
    AcceptedMeasure, MeasureDocument, MeasureResultOwner, MeasureRunContext, MeasureTicket,
    RejectResult,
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

pub struct MeasureResultAdapter {
    owner: MeasureResultOwner,
    state: RunState,
}

impl MeasureResultAdapter {
    pub fn new() -> Option<Self> {
        Some(Self {
            owner: MeasureResultOwner::new()?,
            state: RunState::Idle,
        })
    }

    pub fn state(&self) -> RunState {
        self.state
    }

    pub fn begin(&mut self, context: MeasureRunContext) -> Option<MeasureTicket> {
        let ticket = self.owner.begin(context)?;
        self.state = RunState::Pending(ticket);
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
        wrong.post_instance_id += 1;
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
}
