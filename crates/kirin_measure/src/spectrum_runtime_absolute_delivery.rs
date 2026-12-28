//! One outstanding completion per absolute worker. Ordinary history reads are non-consuming.
use super::*;
use crate::{AbsoluteFrame, AbsoluteTimeline};

#[derive(Clone, Debug, Default)]
pub(in crate::spectrum_runtime) struct AbsoluteSlot {
    pub(super) current: AbsoluteTimeline,
    pending: Option<Completion>,
}

#[derive(Clone, Copy, Debug)]
struct Completion {
    run: u32,
    frame: AbsoluteFrame,
    at: Instant,
}

impl AbsoluteSlot {
    pub(super) fn empty(&self) -> bool {
        self.current.run_id == 0 && self.current.newest().is_none()
    }

    pub(in crate::spectrum_runtime) fn run_id(&self) -> u32 {
        self.current.run_id
    }

    pub(in crate::spectrum_runtime) fn push(&mut self, frame: AbsoluteFrame) {
        if self.current.push(frame) {
            self.pending = Some(Completion {
                run: self.current.run_id,
                frame,
                at: Instant::now(),
            });
        }
    }
}

impl StampedSnapshot<AbsoluteSlot> {
    // Called only by the worker under the history lock, never by a reader.
    pub(in crate::spectrum_runtime) fn start_absolute_run(&mut self, identity: SnapshotIdentity) {
        use std::sync::atomic::AtomicU32;
        static NEXT: AtomicU32 = AtomicU32::new(1);
        if identity != self.identity {
            self.value.pending = None;
        }
        self.value.current.clear();
        self.identity = identity;
        loop {
            self.value.current.run_id = NEXT.fetch_add(1, Ordering::Relaxed);
            if self.value.current.run_id != 0 {
                break;
            }
        }
    }
}

impl SpectrumRuntime {
    // Serialized by the POST session. A failed publication must leave the receipt outstanding.
    pub(crate) fn publish_absolute_history(
        &self,
        now: Instant,
        publish: impl FnOnce(AbsoluteTimeline) -> bool,
    ) -> bool {
        let Some(slot) =
            self.try_current_snapshot(&self.absolute_history, AbsoluteSlot::empty, || {})
        else {
            return true;
        };
        let mut timeline = slot.current;
        if let Some(point) = slot.pending.filter(|_| timeline.newest().is_none()) {
            if now.saturating_duration_since(point.at) < crate::absolute_timeline::RUN_GRACE {
                let waiting = timeline.run_id;
                timeline.run_id = point.run;
                timeline.push(point.frame);
                timeline.handoff = Some((point.at, waiting));
            }
        }
        if !publish(timeline) {
            return false;
        }
        if let Some(sent) = slot.pending {
            if let Ok(mut slot) = self.absolute_history.lock() {
                // A new completion may have replaced the copied point during publication.
                if slot.value.pending.is_some_and(|p| {
                    p.run == sent.run
                        && p.frame.presentation_end_samples == sent.frame.presentation_end_samples
                }) {
                    slot.value.pending = None;
                }
            }
        }
        true
    }
}
