//! Local, non-RT phase and receiver operation share one atomic transition.
use crate::{KIRIN_KEEP_PHASE_IDLE, KIRIN_KEEP_PHASE_PREPARING};
use std::sync::atomic::{AtomicU64, Ordering};

const PHASE_BITS: u32 = 8;
const PHASE_MASK: u64 = (1 << PHASE_BITS) - 1;
const CLOSED: u64 = u64::MAX;

#[derive(Clone, Copy)]
pub(crate) struct ReceiverKeepOperation(u64);

pub(crate) struct KeepPhaseCell(AtomicU64);

impl KeepPhaseCell {
    pub(crate) fn new(phase: u8) -> Self {
        Self(AtomicU64::new(u64::from(phase)))
    }

    pub(crate) fn load(&self, order: Ordering) -> u8 {
        let value = self.0.load(order);
        if value == CLOSED {
            KIRIN_KEEP_PHASE_IDLE
        } else {
            (value & PHASE_MASK) as u8
        }
    }

    /// Existing owner/Stop/close transitions invalidate any receiver operation as one write.
    /// Only destruction is irreversible; a late I/O callback cannot re-open a closed cell.
    pub(crate) fn store(&self, phase: u8, order: Ordering) {
        let mut old = self.0.load(Ordering::Relaxed);
        while old != CLOSED {
            match self
                .0
                .compare_exchange_weak(old, u64::from(phase), order, Ordering::Relaxed)
            {
                Ok(_) => return,
                Err(value) => old = value,
            }
        }
    }

    pub(crate) fn close(&self) {
        self.0.store(CLOSED, Ordering::Release);
    }

    pub(crate) fn accepts_owner_feedback(&self) -> bool {
        self.0.load(Ordering::Acquire) <= PHASE_MASK
    }

    /// Called under the existing local control lock after accepting this receiver signal.
    pub(crate) fn begin_receiver(&self) -> std::io::Result<ReceiverKeepOperation> {
        // Never reuse an id, including if a later generation shares the old millisecond.
        static NEXT: AtomicU64 = AtomicU64::new(1);
        let mut id = NEXT.load(Ordering::Relaxed);
        loop {
            if id >= CLOSED >> PHASE_BITS {
                return Err(std::io::Error::other("Keep operation identity exhausted"));
            }
            match NEXT.compare_exchange_weak(id, id + 1, Ordering::Relaxed, Ordering::Relaxed) {
                Ok(_) => break,
                Err(value) => id = value,
            }
        }
        let operation = ReceiverKeepOperation(id << PHASE_BITS);
        self.0
            .compare_exchange(
                u64::from(KIRIN_KEEP_PHASE_PREPARING),
                operation.preparing(),
                Ordering::AcqRel,
                Ordering::Acquire,
            )
            .map_err(|_| std::io::Error::other("Keep receiver is no longer preparing"))?;
        Ok(operation)
    }

    pub(crate) fn is_receiver_preparing(&self, operation: ReceiverKeepOperation) -> bool {
        self.0.load(Ordering::Acquire) == operation.preparing()
    }

    pub(crate) fn is_receiver_idle(&self, operation: ReceiverKeepOperation) -> bool {
        self.0.load(Ordering::Acquire) == (operation.0 | u64::from(KIRIN_KEEP_PHASE_IDLE))
    }

    pub(crate) fn reconcile_receiver(&self, operation: ReceiverKeepOperation, phase: u8) -> bool {
        self.0
            .compare_exchange(
                operation.0 | u64::from(KIRIN_KEEP_PHASE_IDLE),
                operation.0 | u64::from(phase),
                Ordering::AcqRel,
                Ordering::Acquire,
            )
            .is_ok()
    }

    // Linearizes a verified receiver result against Stop/replacement without taking keep_control.
    pub(crate) fn finish_receiver(&self, operation: ReceiverKeepOperation, phase: u8) -> bool {
        self.0
            .compare_exchange(
                operation.preparing(),
                operation.0 | u64::from(phase),
                Ordering::AcqRel,
                Ordering::Acquire,
            )
            .is_ok()
    }
}

impl ReceiverKeepOperation {
    fn preparing(self) -> u64 {
        self.0 | u64::from(KIRIN_KEEP_PHASE_PREPARING)
    }
}
