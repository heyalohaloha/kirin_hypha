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

/// The worker reports observed counts, not a rate or prediction. Adaptive
/// measurement may discover additional planned points while running.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct RunProgress {
    pub evaluated: u32,
    pub planned: u32,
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
    progress: Option<RunProgress>,
}

impl MeasureResultAdapter {
    pub fn new() -> Option<Self> {
        Some(Self {
            owner: MeasureResultOwner::new()?,
            state: RunState::Idle,
            export_sequence: 0,
            pending_export: None,
            locked_repeat: None,
            progress: None,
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
        self.progress = None;
        Some(ticket)
    }

    /// Only the exact active worker can advance counts. The display freezes
    /// while awaiting stop acknowledgement and never inherits another run.
    pub fn report_progress(&mut self, ticket: MeasureTicket, next: RunProgress) -> bool {
        if self.state != RunState::Pending(ticket)
            || next.planned == 0
            || next.evaluated > next.planned
            || self
                .progress
                .is_some_and(|old| next.evaluated < old.evaluated || next.planned < old.planned)
        {
            return false;
        }
        self.progress = Some(next);
        true
    }

    pub fn current_progress(&self) -> Option<RunProgress> {
        match self.state {
            RunState::Pending(_) | RunState::Stopping(_) => self.progress,
            _ => None,
        }
    }

    /// Internal AUTO ledger only: the final snapshot may use the exact last
    /// worker count after acceptance, never a new run's or fabricated total.
    pub(crate) fn progress_for(&self, ticket: MeasureTicket) -> Option<RunProgress> {
        match self.state {
            RunState::Pending(t)
            | RunState::Stopping(t)
            | RunState::Ready(t)
            | RunState::Partial(t)
            | RunState::Cancelled(t)
            | RunState::Failed(t, _)
                if t == ticket =>
            {
                self.progress
            }
            _ => None,
        }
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
#[path = "measure_result_adapter_tests.rs"]
mod tests;
