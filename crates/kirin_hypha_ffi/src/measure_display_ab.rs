//! Explicit selection of an accepted local SIGNAL result, not auto-capture.
#[path = "measure_display_ab_ffi.rs"]
mod ffi;
use super::{
    ExportError, KirinMeasureDisplayOwner, MeasureDisplayFrame, MeasurePlotAxis,
    MeasurePlotGeometry, MeasureTicket, RunState,
};
use kirin_measure::{
    measure_ab_slots::{MeasureAbSlots, Slot, SlotError, SlotResult, MAX_SLOT_LABEL_CHARS},
    measure_export::Metric,
};

#[derive(Debug, PartialEq, Eq)]
pub enum AbSelectionError {
    NoCurrentAcceptedResult,
    StaleOrForeignView,
    NoPlottableCurve,
    AlreadyPinnedToOtherSlot,
    Ineligible(SlotError),
}

#[derive(Debug)]
pub enum AbOverlayRowError {
    Selection(SlotError),
    MissingRow(Slot),
    DifferentOrdinate,
    TooManyPoints,
    InvalidDocument(ExportError),
    EmptyGeometry(Slot),
}

fn named_row<'a>(
    slot: Slot,
    result: &'a SlotResult,
    id: &str,
) -> Result<&'a Metric, AbOverlayRowError> {
    result
        .document()
        .results
        .iter()
        .find(|row| row.id == id)
        .ok_or(AbOverlayRowError::MissingRow(slot))
}

#[derive(Default)]
pub(super) struct AbViewState {
    slots: MeasureAbSlots,
    // Tickets identify non-RT completions, independently of time or chain labels.
    a: Option<MeasureTicket>,
    b: Option<MeasureTicket>,
    presented_response: Option<(MeasureTicket, u64)>,
}

impl AbViewState {
    fn other_ticket(&self, slot: Slot) -> Option<MeasureTicket> {
        match slot {
            Slot::A => self.b,
            Slot::B => self.a,
        }
    }

    fn replace(&mut self, slot: Slot, ticket: MeasureTicket, result: SlotResult) {
        self.slots.replace(slot, result);
        match slot {
            Slot::A => self.a = Some(ticket),
            Slot::B => self.b = Some(ticket),
        }
    }
}

impl KirinMeasureDisplayOwner {
    /// Pin only after an explicit user action carrying its displayed frame.
    /// Never treat selection of an A/B overlay as acceptance of a pending run.
    pub fn pin_accepted_measure(
        &mut self,
        slot: Slot,
        frame: &MeasureDisplayFrame,
        curve_id: &str,
        axis: MeasurePlotAxis,
    ) -> Result<(), AbSelectionError> {
        let RunState::Ready(current) = self.adapter.state() else {
            return Err(AbSelectionError::NoCurrentAcceptedResult);
        };
        if current != frame.ticket || !self.frame_is_current(frame) {
            return Err(AbSelectionError::StaleOrForeignView);
        }
        // These controls compare two independent measurements. Keeping the
        // opposite slot unchanged avoids showing the same completion twice.
        if self.ab_slots.other_ticket(slot) == Some(current) {
            return Err(AbSelectionError::AlreadyPinnedToOtherSlot);
        }
        // The row must already exist in this displayed frame with this axis.
        // Missing or unsupported identifiers must not produce a drawing.
        if self
            .current_plot_geometry(frame, Some(curve_id), axis)
            .is_none_or(|curve| curve.points.is_empty() && curve.evidence_points.is_empty())
        {
            return Err(AbSelectionError::NoPlottableCurve);
        }
        let accepted = self
            .adapter
            .current_result()
            .ok_or(AbSelectionError::NoCurrentAcceptedResult)?;
        let source = accepted.document();
        // Reopening the same immutable result can issue a different display
        // ticket, but does not create a second independent measurement.
        let other = match slot {
            Slot::A => Slot::B,
            Slot::B => Slot::A,
        };
        if self
            .pinned_measure(other)
            .is_some_and(|pinned| pinned.document() == source)
        {
            return Err(AbSelectionError::AlreadyPinnedToOtherSlot);
        }
        // Display labels have a smaller budget than the immutable document.
        // A long or missing title cannot invalidate an accepted measurement.
        let label: String = [source.condition_name.as_str(), source.pair_name.as_str()]
            .into_iter()
            .map(|name| {
                // The A/B badge is a single line; imported control characters
                // or line separators must not truncate the visible slot label.
                name.chars()
                    .map(|ch| {
                        if ch.is_whitespace() || ch.is_control() {
                            ' '
                        } else {
                            ch
                        }
                    })
                    .collect::<String>()
            })
            .find(|name| !name.trim().is_empty())
            .as_deref()
            .map(str::trim)
            .unwrap_or("Measurement")
            .chars()
            .take(MAX_SLOT_LABEL_CHARS)
            .collect();
        let pinned = SlotResult::new(label, source).map_err(AbSelectionError::Ineligible)?;
        self.ab_slots.replace(slot, current, pinned);
        Ok(())
    }

    pub fn pinned_measure(&self, slot: Slot) -> Option<&SlotResult> {
        self.ab_slots.slots.selected(slot)
    }

    pub fn ab_overlay(&self) -> Result<(&SlotResult, &SlotResult), SlotError> {
        self.ab_slots.slots.overlay()
    }

    /// Resolve two pinned rows only when their measurement basis and ordinate
    /// agree. They may have different adaptive frequency grids; use each
    /// original grid, never calculate an A-minus-B line or fill a gap.
    pub fn ab_overlay_row(
        &self,
        id: &str,
        axis: MeasurePlotAxis,
        max_points: usize,
    ) -> Result<[MeasurePlotGeometry; 2], AbOverlayRowError> {
        let (a, b) = self.ab_overlay().map_err(AbOverlayRowError::Selection)?;
        let a_row = named_row(Slot::A, a, id)?;
        let b_row = named_row(Slot::B, b, id)?;
        if a_row.unit != b_row.unit || a_row.basis != b_row.basis || !axis.matches(id, &a_row.unit)
        {
            return Err(AbOverlayRowError::DifferentOrdinate);
        }
        if a_row
            .curve
            .len()
            .checked_add(b_row.curve.len())
            .is_none_or(|n| n > max_points)
        {
            return Err(AbOverlayRowError::TooManyPoints);
        }
        let geometry = |slot, result: &SlotResult, row: &Metric| {
            let rate = result.document().sample_rate_hz;
            let prepared = row
                .prepare_curve(rate)
                .map_err(AbOverlayRowError::InvalidDocument)?;
            let geometry = MeasurePlotGeometry::from_grid(rate, prepared.points().iter().copied());
            if geometry.points.is_empty() && geometry.evidence_points.is_empty() {
                return Err(AbOverlayRowError::EmptyGeometry(slot));
            }
            Ok(geometry)
        };
        Ok([geometry(Slot::A, a, a_row)?, geometry(Slot::B, b, b_row)?])
    }
}
