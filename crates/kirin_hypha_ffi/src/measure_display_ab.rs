//! Explicit selection of an accepted local SIGNAL result, not auto-capture.
use super::{KirinMeasureDisplayOwner, MeasureDisplayFrame, MeasurePlotAxis, RunState};
use kirin_measure::measure_ab_slots::{Slot, SlotError, SlotResult};

#[derive(Debug, PartialEq, Eq)]
pub enum AbSelectionError {
    NoCurrentAcceptedResult,
    StaleOrForeignView,
    NoPlottableCurve,
    Ineligible(SlotError),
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
        // The row must already exist in this displayed frame with this axis.
        // Missing or unsupported identifiers must not produce a drawing.
        if self
            .current_plot_geometry(frame, Some(curve_id), axis)
            .is_none_or(|curve| curve.ordinary.is_empty() && curve.evidence.is_empty())
        {
            return Err(AbSelectionError::NoPlottableCurve);
        }
        let accepted = self
            .adapter
            .current_result()
            .ok_or(AbSelectionError::NoCurrentAcceptedResult)?;
        let source = accepted.document();
        let pinned = SlotResult::new(source.condition_name.clone(), source.clone())
            .map_err(AbSelectionError::Ineligible)?;
        self.ab_slots.replace(slot, pinned);
        Ok(())
    }

    pub fn pinned_measure(&self, slot: Slot) -> Option<&SlotResult> {
        self.ab_slots.selected(slot)
    }

    pub fn ab_overlay(&self) -> Result<(&SlotResult, &SlotResult), SlotError> {
        self.ab_slots.overlay()
    }
}
