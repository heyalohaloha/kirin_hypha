//! Processor-owned non-RT MEASURE lifetime and owned view projection.
//! The current live-meter ABI does not own MeasureResultAdapter and is not used here.

use std::sync::{
    atomic::{AtomicBool, Ordering},
    mpsc::{self, Receiver, SyncSender, TryRecvError},
    Arc,
};
use std::{io, num::NonZeroU32};
#[path = "measure_probe_post_ingress.rs"]
pub mod post_capture;
#[path = "measure_signal_rt_port.rs"]
pub mod signal_rt_port;
#[path = "measure_signal_worker.rs"]
mod signal_worker;
use crate::measure_export_ffi::{MeasureFileRequest, MeasureFileRequests};
use kirin_measure::measure_completed_document::{
    completed_local_document, CompletedDocumentError, CompletedLocalMeasurement,
};
use kirin_measure::measure_export::{Basis, ExportError, MeasureDocument, Source};
use kirin_measure::measure_presentation::{CurveCoverage, VisualPoint};
use kirin_measure::measure_result_owner::adapter::{
    MeasureResultAdapter, PrepareExportError, RunFailure, RunState, SelectedExportError, Update,
    WorkerEvent,
};
use kirin_measure::measure_result_owner::{MeasureRunContext, MeasureTicket};
pub use signal_worker::*;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SoundViewUnavailable {
    AuthorityUnavailable,
    NoAlignedLoudness,
}

/// UI-only projection: blanks remain empty until an exact live TIME pair is available.
pub fn measure_sound_view(
    exchange: &kirin_measure::meter_delta_history::MeterDeltaHistoryExchange,
    expected: &kirin_measure::meter_delta_history::TimeComparisonView,
    cutoff: u64,
) -> Result<Vec<kirin_measure::meter_delta_history::SoundPairPoint>, SoundViewUnavailable> {
    let points = exchange
        .paired_sound_window(expected, cutoff)
        .ok_or(SoundViewUnavailable::AuthorityUnavailable)?;
    if points.is_empty() {
        return Err(SoundViewUnavailable::NoAlignedLoudness);
    }
    Ok(points)
}

#[path = "measure_display_ab.rs"]
mod ab;
pub use ab::{AbOverlayRowError, AbSelectionError};
#[path = "measure_display_geometry.rs"]
mod geometry;
pub use geometry::{MeasureEvidencePoint, MeasurePlotAxis, MeasurePlotGeometry};
#[path = "measure_display_cancel.rs"]
mod cancel;
#[path = "measure_display_file_ffi.rs"]
mod file_ffi;
pub use cancel::LocalMeasureCancellation;
type TerminalResult = Result<Box<MeasureDocument>, RunFailure>;
type PendingResult = (MeasureTicket, Receiver<TerminalResult>, Arc<AtomicBool>);
/// Single-use completion endpoint for one specific local, non-RT worker.
/// Its endpoint cannot provide or substitute a ticket.
pub struct MeasureCompletion {
    ticket: MeasureTicket,
    send: SyncSender<TerminalResult>,
    context: MeasureRunContext,
    planned_points: NonZeroU32,
    active: Arc<AtomicBool>,
}

#[derive(Debug)]
pub enum MeasureCompletionError {
    Document(CompletedDocumentError),
    Retired,
}

impl MeasureCompletion {
    /// Send only a completed v1 result derived from this endpoint's start
    /// conditions. A document cannot substitute a different source or plan.
    pub fn complete(
        self,
        observed: CompletedLocalMeasurement,
    ) -> Result<(), MeasureCompletionError> {
        if !self.active.load(Ordering::Acquire) {
            return Err(MeasureCompletionError::Retired);
        }
        let validated = completed_local_document(self.context, self.planned_points, observed);
        match validated {
            Ok(document) => self
                .send
                .try_send(Ok(Box::new(document)))
                .map_err(|_| MeasureCompletionError::Retired),
            Err(error) => {
                let _ = self.send.try_send(Err(RunFailure::AnalysisFailed));
                Err(MeasureCompletionError::Document(error))
            }
        }
    }

    #[cfg(all(debug_assertions, feature = "measure-dev-boundary"))]
    pub(super) fn active_flag(&self) -> Arc<AtomicBool> {
        Arc::clone(&self.active)
    }

    pub fn fail(self, reason: RunFailure) -> bool {
        self.send.try_send(Err(reason)).is_ok()
    }
}

/// Opaque to the editor and independent of the replaceable live engine.
pub struct KirinMeasureDisplayOwner {
    adapter: MeasureResultAdapter,
    files: MeasureFileRequests,
    ab_slots: ab::AbViewState,
    pending: Option<PendingResult>,
}

impl KirinMeasureDisplayOwner {
    /// A non-RT producer receives an endpoint, never access to the owner.
    /// Start alone supplies no result and does not start capture or playback.
    pub fn begin_local_result(
        &mut self,
        context: MeasureRunContext,
        planned_points: NonZeroU32,
    ) -> Option<MeasureCompletion> {
        let ticket = self.adapter.begin(context.clone())?;
        self.retire_pending();
        self.files.retire(&mut self.adapter);
        let (send, receive) = mpsc::sync_channel(1);
        let active = Arc::new(AtomicBool::new(true));
        self.pending = Some((ticket, receive, Arc::clone(&active)));
        Some(MeasureCompletion {
            ticket,
            send,
            context,
            planned_points,
            active,
        })
    }

    /// This is a read operation. Waiting or failure is not a zero result,
    /// and a new selection cannot acquire the previous trial's frame.
    pub fn display_state(&self) -> RunState {
        self.adapter.state()
    }

    /// Capture the selection once for an AUTO overview and its detail pages.
    /// Only an accepted trial can provide a frame to reuse on those pages.
    pub fn capture_display_selection(
        &self,
        ids: &[&str],
        max_points: usize,
    ) -> Result<Option<MeasureDisplayFrame>, ExportError> {
        let (RunState::Ready(ticket) | RunState::Partial(ticket)) = self.display_state() else {
            return Ok(None);
        };
        self.copy_selected_frame(ticket, ids, max_points)
    }

    /// Reuse the selected trial when a detail requests different rows. Never
    /// refresh a stale view with rows from whichever trial is current now.
    pub fn copy_display_detail(
        &self,
        selection: &MeasureDisplayFrame,
        ids: &[&str],
        max_points: usize,
    ) -> Result<Option<MeasureDisplayFrame>, ExportError> {
        if !self.frame_is_current(selection) {
            return Ok(None);
        }
        self.copy_selected_frame(selection.ticket, ids, max_points)
    }

    /// Summary cards may read only from an owned frame still valid here.
    pub fn current_summary_rows<'a>(
        &self,
        frame: &'a MeasureDisplayFrame,
    ) -> Option<&'a [Option<MeasureDisplaySeries>]> {
        self.frame_is_current(frame)
            .then_some(frame.series.as_slice())
    }

    fn frame_is_current(&self, frame: &MeasureDisplayFrame) -> bool {
        self.display_state() == frame.state
    }

    /// Copy AUTO/SIGNAL requests from one accepted run, in their requested order.
    /// Missing IDs remain None; no L/R IDs or values are manufactured here.
    pub fn copy_selected_frame(
        &self,
        ticket: MeasureTicket,
        ids: &[&str],
        max_points: usize,
    ) -> Result<Option<MeasureDisplayFrame>, ExportError> {
        copy_selected_frame(&self.adapter, ticket, ids, max_points)
    }

    /// A copied frame is not presentation authority once selection advances.
    pub fn current_plot_row<'a>(
        &self,
        frame: &'a MeasureDisplayFrame,
        id: Option<&str>,
        axis: MeasurePlotAxis,
    ) -> MeasurePlotRow<'a> {
        if !self.frame_is_current(frame) {
            return MeasurePlotRow::Stale;
        }
        frame.plot_row(id, axis)
    }

    /// Project only current, unit-matched rows using U29 geometry. Do not
    /// collapse missing positions or pass evidence envelopes as ordinary lines.
    pub fn current_plot_geometry(
        &self,
        frame: &MeasureDisplayFrame,
        id: Option<&str>,
        axis: MeasurePlotAxis,
    ) -> Option<MeasurePlotGeometry> {
        let MeasurePlotRow::Admitted(series) = self.current_plot_row(frame, id, axis) else {
            return None;
        };
        Some(MeasurePlotGeometry::from_series(series))
    }

    /// Only the editor's currently presented trial can initiate a save.
    /// A stale click does not retire a newer pending chooser.
    pub fn prepare_selected_export(
        &mut self,
        ticket: MeasureTicket,
    ) -> Result<MeasureFileRequest, PrepareExportError> {
        if !matches!(
            self.adapter.state(),
            RunState::Ready(current) | RunState::Partial(current) if current == ticket
        ) {
            return Err(PrepareExportError::NoCurrentResult);
        }
        self.files.prepare(&mut self.adapter)
    }

    pub fn cancel_selected_export(&mut self, request: &MeasureFileRequest) -> bool {
        self.files.cancel(&mut self.adapter, request)
    }

    /// Destination selection and user approval are external to the owner.
    /// Its request token can only be consumed once, for the prepared bytes.
    pub fn write_selected_export(
        &mut self,
        request: &MeasureFileRequest,
        writer: impl FnOnce(&[u8]) -> io::Result<()>,
    ) -> Result<(), SelectedExportError> {
        self.files
            .write_selected(&mut self.adapter, request, writer)
    }

    fn retire_pending(&mut self) {
        if let Some((_, _, active)) = self.pending.take() {
            active.store(false, Ordering::Release);
        }
    }

    fn receive_terminal(&mut self) {
        let Some((ticket, pending, _)) = self.pending.as_ref() else {
            return;
        };
        let ticket = *ticket;
        let event = match pending.try_recv() {
            Ok(Ok(document)) => WorkerEvent::Complete { ticket, document },
            Ok(Err(reason)) => WorkerEvent::Failed { ticket, reason },
            Err(TryRecvError::Empty) => return,
            Err(TryRecvError::Disconnected) => WorkerEvent::Failed {
                ticket,
                reason: RunFailure::AnalysisFailed,
            },
        };
        self.retire_pending();
        if matches!(self.adapter.deliver(event), Update::Rejected(_)) {
            // An invalid final document is not a retry, a zero, or a ready state.
            let _ = self.adapter.deliver(WorkerEvent::Failed {
                ticket,
                reason: RunFailure::AnalysisFailed,
            });
        }
    }
}

impl Drop for KirinMeasureDisplayOwner {
    fn drop(&mut self) {
        self.retire_pending();
        self.files.retire(&mut self.adapter);
        if let RunState::Pending(ticket) | RunState::Stopping(ticket) = self.adapter.state() {
            self.adapter.cancel(ticket);
        }
        // Accepted tickets die with the adapter. No ticket or borrowed result escapes to C.
    }
}

/// Call once on the POST processor's non-RT service path.
#[no_mangle]
pub extern "C" fn kirin_hypha_measure_display_owner_create() -> *mut KirinMeasureDisplayOwner {
    MeasureResultAdapter::new().map_or(std::ptr::null_mut(), |adapter| {
        Box::into_raw(Box::new(KirinMeasureDisplayOwner {
            adapter,
            files: MeasureFileRequests::default(),
            ab_slots: Default::default(),
            pending: None,
        }))
    })
}

/// # Safety
/// A non-null pointer must come from create and have no outstanding calls.
/// This consumes it exactly once, outside the audio thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_display_owner_destroy(
    owner: *mut KirinMeasureDisplayOwner,
) {
    if !owner.is_null() {
        drop(unsafe { Box::from_raw(owner) });
    }
}

/// # Safety
/// A non-null pointer must be the live handle returned by create, exclusively
/// borrowed for this non-RT call. The worker can only own the one-shot endpoint.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_display_owner_service(
    owner: *mut KirinMeasureDisplayOwner,
) {
    if let Some(owner) = unsafe { owner.as_mut() } {
        owner.receive_terminal();
    }
}

/// Read the owner status on the non-RT UI/service thread without starting anything.
///
/// # Safety
/// If non-null, owner must be the live handle and not concurrently mutated.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_display_owner_state(
    owner: *const KirinMeasureDisplayOwner,
) -> u8 {
    // Keep codes in sync with the local view constants in kirin_hypha_ffi.h.
    match unsafe { owner.as_ref() }.map(KirinMeasureDisplayOwner::display_state) {
        None => 0,
        Some(RunState::Idle) => 1,
        Some(RunState::Pending(_)) => 2,
        Some(RunState::Stopping(_)) => 3,
        Some(RunState::Partial(_)) => 4,
        Some(RunState::Cancelled(_)) => 5,
        Some(RunState::Failed(_, _)) => 6,
        Some(RunState::Ready(_)) => 7,
    }
}

/// One read-only projection of an accepted trial. Series contain their own
/// basis, units and per-point state; a missing entry is not a numeric zero.
#[derive(Debug)]
pub struct MeasureDisplayFrame {
    ticket: MeasureTicket,
    state: RunState,
    series: Vec<Option<MeasureDisplaySeries>>,
}

#[derive(Debug)]
pub enum MeasurePlotRow<'a> {
    Stale,
    Unassigned,
    Missing,
    AxisMismatch,
    Admitted(&'a MeasureDisplaySeries),
}

impl MeasureDisplayFrame {
    /// Select a named read-only row from this frame. No positional or unit
    /// fallback: the window provides the exact series ID and expected axis.
    fn plot_row(&self, id: Option<&str>, axis: MeasurePlotAxis) -> MeasurePlotRow<'_> {
        let Some(id) = id else {
            return MeasurePlotRow::Unassigned;
        };
        let Some(series) = self.series.iter().flatten().find(|series| series.id == id) else {
            return MeasurePlotRow::Missing;
        };
        if !axis.matches(&series.id, &series.unit) {
            return MeasurePlotRow::AxisMismatch;
        }
        MeasurePlotRow::Admitted(series)
    }
}

fn copy_selected_frame(
    adapter: &MeasureResultAdapter,
    ticket: MeasureTicket,
    ids: &[&str],
    max_points: usize,
) -> Result<Option<MeasureDisplayFrame>, ExportError> {
    const MAX_SERIES: usize = 32;
    let state = adapter.state();
    if !matches!(state, RunState::Ready(current) | RunState::Partial(current) if current == ticket)
    {
        return Ok(None);
    }
    if ids.len() > MAX_SERIES {
        return Err(ExportError::TooLarge);
    }
    let mut remaining = max_points;
    let mut series = Vec::with_capacity(ids.len());
    for id in ids {
        let next = copy_current_series(adapter, id, remaining)?;
        if let Some(value) = &next {
            remaining -= value.points.len();
        }
        series.push(next);
    }
    Ok(Some(MeasureDisplayFrame {
        ticket,
        state,
        series,
    }))
}

/// Values must be copied while the non-RT result owner is held. No pointer or
/// string view into the adapter may outlive that owner or reach the UI bridge.
#[derive(Debug)]
pub struct MeasureDisplaySeries {
    pub id: String,
    pub unit: String,
    pub basis: Basis,
    pub source: Source,
    pub sample_rate_hz: u32,
    pub state: RunState,
    pub summary: VisualPoint,
    pub summary_spread: Option<f64>,
    pub points: Vec<MeasureDisplayPoint>,
    pub coverage: CurveCoverage,
}

#[derive(Debug)]
pub struct MeasureDisplayPoint {
    pub frequency_hz: f64,
    pub visual: VisualPoint,
    pub spread: Option<f64>,
}

/// Project one exact series and put a bound on the number of copied points.
/// A result or series that is absent is not a measured zero. The outer
/// controller owns selection identity and must discard obsolete completions.
pub fn copy_current_series(
    adapter: &MeasureResultAdapter,
    id: &str,
    max_points: usize,
) -> Result<Option<MeasureDisplaySeries>, ExportError> {
    let Some(current) = adapter.current_result() else {
        return Ok(None);
    };
    let doc = current.document();
    let Some(metric) = doc.results.iter().find(|metric| metric.id == id) else {
        return Ok(None);
    };
    if metric.curve.len() > max_points {
        return Err(ExportError::TooLarge);
    }
    let prepared = metric.prepare_curve(doc.sample_rate_hz)?;
    let points = prepared
        .points()
        .iter()
        .zip(&metric.curve)
        .map(|(&(frequency_hz, visual), point)| MeasureDisplayPoint {
            frequency_hz,
            visual,
            spread: point.spread,
        })
        .collect();
    Ok(Some(MeasureDisplaySeries {
        id: prepared.id.to_owned(),
        unit: prepared.unit.to_owned(),
        basis: prepared.basis,
        source: doc.source,
        sample_rate_hz: doc.sample_rate_hz,
        state: adapter.state(),
        summary: prepared.summary(),
        summary_spread: metric.spread,
        points,
        coverage: prepared.coverage(),
    }))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn unstarted_measure_has_no_series_instead_of_zero() {
        let adapter = MeasureResultAdapter::new().expect("test owner");
        assert!(copy_current_series(&adapter, "absent", 0)
            .expect("empty is valid")
            .is_none());
    }
}
