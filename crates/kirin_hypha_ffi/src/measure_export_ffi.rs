//! Non-RT owner-side lifecycle for the local file chooser.

use kirin_measure::measure_result_owner::MeasureTicket;
use std::{
    io,
    sync::{
        atomic::{AtomicU64, Ordering},
        Arc,
    },
};

use kirin_measure::measure_result_owner::adapter::{
    ExportIntent, MeasureResultAdapter, PrepareExportError, SelectedExportError,
};

/// An in-process request identity. It is never serialized or exposed as a pointer to C++.
#[derive(Clone)]
pub struct MeasureFileRequest(Arc<u8>);

/// Must remain on the same non-RT owner as its MeasureResultAdapter.
#[derive(Default)]
pub struct MeasureFileRequests {
    pending: Option<(MeasureFileRequest, ExportIntent)>,
    bridge_request: Option<(u64, MeasureFileRequest)>,
    presented: Option<(MeasureTicket, u64)>,
}

pub(crate) fn next_measure_token(last: &AtomicU64) -> Option<u64> {
    let mut current = last.load(Ordering::Relaxed);
    loop {
        let next = current.checked_add(1)?;
        match last.compare_exchange_weak(current, next, Ordering::Relaxed, Ordering::Relaxed) {
            Ok(_) => return Some(next),
            Err(observed) => current = observed,
        }
    }
}

pub(crate) fn next_presentation_id() -> Option<u64> {
    static LAST: AtomicU64 = AtomicU64::new(0);
    next_measure_token(&LAST)
}

impl MeasureFileRequests {
    pub(crate) fn has_request(&self) -> bool {
        self.pending.is_some()
    }

    pub(crate) fn presentation(&mut self, ticket: MeasureTicket) -> u64 {
        if let Some((current, presented)) = self.presented {
            if current == ticket {
                return presented;
            }
        }
        let Some(presented) = next_presentation_id() else {
            return 0;
        };
        self.presented = Some((ticket, presented));
        presented
    }

    pub(crate) fn prepare_bridge(
        &mut self,
        adapter: &mut MeasureResultAdapter,
        ticket: MeasureTicket,
        presentation: u64,
    ) -> Result<u64, PrepareExportError> {
        if self.presented != Some((ticket, presentation)) {
            return Err(PrepareExportError::NoCurrentResult);
        }
        let id = next_presentation_id().ok_or(PrepareExportError::SequenceExhausted)?;
        let prepared = self.prepare(adapter);
        // The result remains the same on a preparation error; only the old
        // chooser permission was retired. Keep the displayed token usable.
        self.presented = Some((ticket, presentation));
        self.bridge_request = Some((id, prepared?));
        Ok(id)
    }

    pub(crate) fn take_bridge(&mut self, id: u64) -> Option<MeasureFileRequest> {
        if self.bridge_request.as_ref().map(|(pending, _)| *pending) != Some(id) {
            return None;
        }
        self.bridge_request.take().map(|(_, request)| request)
    }

    pub fn prepare(
        &mut self,
        adapter: &mut MeasureResultAdapter,
    ) -> Result<MeasureFileRequest, PrepareExportError> {
        // The adapter can reject a new prepare before clearing its old intent.
        self.retire(adapter);
        let intent = adapter.prepare_export_checked()?;
        let request = MeasureFileRequest(Arc::new(0));
        self.pending = Some((request.clone(), intent));
        Ok(request)
    }

    fn pop(&mut self, request: &MeasureFileRequest) -> Option<ExportIntent> {
        if !self
            .pending
            .as_ref()
            .is_some_and(|(current, _)| Arc::ptr_eq(&current.0, &request.0))
        {
            return None;
        }
        self.pending.take().map(|(_, intent)| intent)
    }

    pub fn cancel(
        &mut self,
        adapter: &mut MeasureResultAdapter,
        request: &MeasureFileRequest,
    ) -> bool {
        self.pop(request)
            .is_some_and(|intent| adapter.cancel_export(intent))
    }

    /// Call only for the destination confirmed by the chooser. The writer is
    /// entered only after the result owner rechecks the original ticket.
    pub fn write_selected(
        &mut self,
        adapter: &mut MeasureResultAdapter,
        request: &MeasureFileRequest,
        writer: impl FnOnce(&[u8]) -> io::Result<()>,
    ) -> Result<(), SelectedExportError> {
        let intent = self.pop(request).ok_or(SelectedExportError::StaleIntent)?;
        adapter.write_selected_export(intent, writer)
    }

    /// Use on selection retirement and before the adapter owner is destroyed.
    pub fn retire(&mut self, adapter: &mut MeasureResultAdapter) {
        self.bridge_request = None;
        self.presented = None;
        if let Some((_, intent)) = self.pending.take() {
            adapter.cancel_export(intent);
        }
    }
}
