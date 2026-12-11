//! Explicit selection of an accepted local SIGNAL result, not auto-capture.
use super::{
    KirinMeasureDisplayOwner, MeasureDisplayFrame, MeasurePlotAxis, MeasureTicket, RunState,
};
use kirin_measure::measure_ab_slots::{MeasureAbSlots, Slot, SlotError, SlotResult};

#[derive(Debug, PartialEq, Eq)]
pub enum AbSelectionError {
    NoCurrentAcceptedResult,
    StaleOrForeignView,
    NoPlottableCurve,
    AlreadyPinnedToOtherSlot,
    Ineligible(SlotError),
}

#[derive(Default)]
pub(super) struct AbViewState {
    slots: MeasureAbSlots,
    // Tickets identify non-RT completions, independently of time or chain labels.
    a: Option<MeasureTicket>,
    b: Option<MeasureTicket>,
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
        // A custom condition name is optional. Keep the exact measured pair's
        // recorded name instead of rejecting an otherwise eligible result.
        let label = if source.condition_name.trim().is_empty() {
            &source.pair_name
        } else {
            &source.condition_name
        };
        let pinned =
            SlotResult::new(label.clone(), source.clone()).map_err(AbSelectionError::Ineligible)?;
        self.ab_slots.replace(slot, current, pinned);
        Ok(())
    }

    pub fn pinned_measure(&self, slot: Slot) -> Option<&SlotResult> {
        self.ab_slots.slots.selected(slot)
    }

    pub fn ab_overlay(&self) -> Result<(&SlotResult, &SlotResult), SlotError> {
        self.ab_slots.slots.overlay()
    }
}
