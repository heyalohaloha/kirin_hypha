//! Explicit selection of an accepted local SIGNAL result, not auto-capture.
use super::{KirinMeasureDisplayOwner, MeasureTicket, RunState};
use kirin_measure::measure_ab_slots::{Slot, SlotError, SlotResult};

#[derive(Debug, PartialEq, Eq)]
pub enum AbSelectionError {
    NoCurrentAcceptedResult,
    WrongTicket,
    Ineligible(SlotError),
}

impl KirinMeasureDisplayOwner {
    /// Pin only after an explicit user action carrying a display ticket.
    /// Never treat selection of an A/B overlay as acceptance of a pending run.
    pub fn pin_accepted_measure(
        &mut self,
        slot: Slot,
        ticket: MeasureTicket,
    ) -> Result<(), AbSelectionError> {
        let RunState::Ready(current) = self.adapter.state() else {
            return Err(AbSelectionError::NoCurrentAcceptedResult);
        };
        if current != ticket {
            return Err(AbSelectionError::WrongTicket);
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
