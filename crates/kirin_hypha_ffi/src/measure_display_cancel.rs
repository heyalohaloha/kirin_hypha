//! Local, exact-ticket cancellation for the non-RT product controller.
use super::{Arc, KirinMeasureDisplayOwner, MeasureCompletion, MeasureTicket, Update};
use std::sync::{atomic::AtomicBool, Weak};

/// Authority for the active owner endpoint only. Cannot start, publish, or
/// stop host audio. The controller still revokes the physical write first.
pub struct LocalMeasureCancellation {
    ticket: MeasureTicket,
    active: Weak<AtomicBool>,
}

impl MeasureCompletion {
    /// Obtain this before transferring the completion endpoint to the worker.
    pub fn local_cancellation(&self) -> LocalMeasureCancellation {
        LocalMeasureCancellation {
            ticket: self.ticket,
            active: Arc::downgrade(&self.active),
        }
    }
}

impl KirinMeasureDisplayOwner {
    /// Retire a specific local result after the control path has stopped it.
    /// A stale token, completed result or token from another owner is inert.
    pub fn cancel_local_result(&mut self, authorization: &LocalMeasureCancellation) -> bool {
        let Some((ticket, _, active)) = self.pending.as_ref() else {
            return false;
        };
        if *ticket != authorization.ticket
            || !authorization
                .active
                .upgrade()
                .is_some_and(|same| Arc::ptr_eq(active, &same))
            || self.adapter.cancel(*ticket) != Update::Applied
        {
            return false;
        }
        self.retire_pending();
        self.files.retire(&mut self.adapter);
        true
    }
}
