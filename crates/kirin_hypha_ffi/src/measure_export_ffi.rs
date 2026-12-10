//! Non-RT owner-side lifecycle for a future local file chooser.
//! No C ABI is published until the product has a designated adapter owner.

use std::{io, sync::Arc};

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
}

impl MeasureFileRequests {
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
        if let Some((_, intent)) = self.pending.take() {
            adapter.cancel_export(intent);
        }
    }
}
