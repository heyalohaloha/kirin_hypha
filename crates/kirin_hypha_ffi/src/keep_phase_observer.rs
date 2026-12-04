//! Receiving POST's non-RT phase observer for one exact Keep.
use super::phase_cell::{KeepPhaseCell, ReceiverKeepOperation};
use crate::{KIRIN_KEEP_PHASE_ARMED, KIRIN_KEEP_PHASE_IDLE};
use kirin_measure::capture_generation_tx::{
    try_activate_capture_publication, wait_for_capture_publication, CaptureActivation,
    CapturePublication,
};
use kirin_measure::{read_signal, CaptureGeneration, SignalStatus};
use std::path::PathBuf;
use std::sync::Arc;
use std::time::{Duration, Instant};

struct KeepPhaseObserver {
    base: PathBuf,
    project: String,
    post: String,
    generation: CaptureGeneration,
    phase: Arc<KeepPhaseCell>,
    operation: ReceiverKeepOperation,
}

impl KeepPhaseObserver {
    fn exact_acknowledgement(&self) -> bool {
        let Some(member) = self.generation.member(&self.project, &self.post) else {
            return false;
        };
        read_signal(&self.base, &self.project, &self.post).is_some_and(|s| {
            s.status == SignalStatus::Acknowledged
                && s.requested_by == self.post
                && s.target_pre_instance_id == member.pre_instance_id
                && s.capture_generation_id == self.generation.capture_generation_id
                && s.generation_started_at_ms == self.generation.started_at_ms
                && s.session_id == member.record_session_id
        })
    }

    fn observe(&self, now: impl FnMut() -> Instant, mut pause: impl FnMut()) -> CapturePublication {
        let current = || self.phase.is_receiver_preparing(self.operation);
        let outcome =
            wait_for_capture_publication(&self.base, &self.generation, current, now, &mut pause);
        if outcome == CapturePublication::Active {
            while current() && self.exact_acknowledgement() {
                // The observer owns neither local Keep control nor the publisher's exclusive
                // lock. Disk reads are outside Keep control; the only mutation is the CAS for
                // this exact local operation under existing shared lifecycle access.
                match try_activate_capture_publication(&self.base, &self.generation, || {
                    self.phase
                        .finish_receiver(self.operation, KIRIN_KEEP_PHASE_ARMED)
                }) {
                    CaptureActivation::Applied => return CapturePublication::Active,
                    CaptureActivation::Retry => pause(),
                    CaptureActivation::Ended => break,
                }
            }
        }
        // Inaccessible storage has no authority to keep the old UI in PREPARING. The local
        // operation, not a fresh signal read, proves which display transition is safe.
        self.phase
            .finish_receiver(self.operation, KIRIN_KEEP_PHASE_IDLE);
        if outcome == CapturePublication::Active {
            CapturePublication::Ended
        } else {
            outcome
        }
    }
}

pub(super) fn spawn_keep_phase_observer(
    base: PathBuf,
    project: String,
    post: String,
    generation: CaptureGeneration,
    phase: Arc<KeepPhaseCell>,
) -> std::io::Result<()> {
    let operation = phase.begin_receiver()?;
    let observer = KeepPhaseObserver {
        base,
        project,
        post,
        generation,
        phase,
        operation,
    };
    std::thread::Builder::new()
        .name("hypha-arm-observer".to_string())
        .spawn(move || {
            observer.observe(Instant::now, || {
                std::thread::sleep(Duration::from_millis(10))
            });
        })
        .map(|_| ())
}

#[cfg(test)]
#[path = "keep_phase_observer_tests.rs"]
mod tests;
