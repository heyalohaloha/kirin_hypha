//! Non-RT AUTO inventory. A plan is not capture authority and carries no fake results.
use std::num::NonZeroU32;

use crate::measure_result_owner::MeasureTicket;

#[repr(usize)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum AutoItem {
    FrequencyLevel,
    PhaseAndGroupDelay,
    Impulse,
    StaticTransfer,
    AttackAndRelease,
    Distortion,
    Aliasing,
    Stereo,
    Hardware,
    Decay,
    ProcessingLoad,
}

pub const AUTO_ORDER: [AutoItem; 11] = [
    AutoItem::FrequencyLevel,
    AutoItem::PhaseAndGroupDelay,
    AutoItem::Impulse,
    AutoItem::StaticTransfer,
    AutoItem::AttackAndRelease,
    AutoItem::Distortion,
    AutoItem::Aliasing,
    AutoItem::Stereo,
    AutoItem::Hardware,
    AutoItem::Decay,
    AutoItem::ProcessingLoad,
];

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum AutoItemState {
    NotPlanned,
    Uncalibrated,
    Planned { evaluated: u32, planned: NonZeroU32 },
    Observed { points: NonZeroU32 },
}

pub struct AutoInventory {
    ticket: MeasureTicket,
    rows: [AutoItemState; AUTO_ORDER.len()],
    closed: bool,
}

impl AutoInventory {
    /// No approved hardware bridge is connected at this boundary. Even an
    /// accidental count supplied by the caller cannot schedule hardware.
    /// Other counts must come from the caller's actual observation plan.
    pub fn without_hardware(
        ticket: MeasureTicket,
        counts: [Option<NonZeroU32>; AUTO_ORDER.len()],
    ) -> Self {
        let mut rows = counts.map(|count| match count {
            Some(planned) => AutoItemState::Planned {
                evaluated: 0,
                planned,
            },
            None => AutoItemState::NotPlanned,
        });
        rows[AutoItem::Hardware as usize] = AutoItemState::Uncalibrated;
        Self {
            ticket,
            rows,
            closed: false,
        }
    }

    /// Counts record observed points, not successful documents. Retrying the
    /// same accounting update is harmless; stale updates cannot replace data.
    pub fn observe(&mut self, ticket: MeasureTicket, item: AutoItem, evaluated: u32) -> bool {
        if self.closed || ticket != self.ticket {
            return false;
        }
        let row = &mut self.rows[item as usize];
        if let AutoItemState::Observed { points } = *row {
            return evaluated == points.get();
        }
        let AutoItemState::Planned {
            evaluated: previous,
            planned,
        } = *row
        else {
            return false;
        };
        if evaluated < previous || evaluated > planned.get() {
            return false;
        }
        *row = if evaluated == planned.get() {
            AutoItemState::Observed { points: planned }
        } else {
            AutoItemState::Planned { evaluated, planned }
        };
        true
    }

    /// Closing freezes what was observed. It is not a guarantee of valid
    /// result data, nor an instruction to stop or restart a host probe.
    pub fn close(&mut self, ticket: MeasureTicket) -> bool {
        if self.closed || ticket != self.ticket {
            return false;
        }
        self.closed = true;
        true
    }

    pub fn row(&self, ticket: MeasureTicket, item: AutoItem) -> Option<AutoItemState> {
        (ticket == self.ticket).then_some(self.rows[item as usize])
    }

    pub fn counts(&self, ticket: MeasureTicket) -> Option<(u64, u64)> {
        if ticket != self.ticket {
            return None;
        }
        Some(
            self.rows
                .iter()
                .fold((0, 0), |(done, total), row| match *row {
                    AutoItemState::Planned { evaluated, planned } => (
                        done + u64::from(evaluated),
                        total + u64::from(planned.get()),
                    ),
                    AutoItemState::Observed { points } => (
                        done + u64::from(points.get()),
                        total + u64::from(points.get()),
                    ),
                    AutoItemState::NotPlanned | AutoItemState::Uncalibrated => (done, total),
                }),
        )
    }
}
