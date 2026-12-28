//! Control-thread fixture receipts after ATTACK input processing and publication.
use super::*;
use std::time::Duration;

// join はハンドルを消費する。停止を待つ試験だけ実際の返り値を預け、
// 次の set_enabled で通常どおり世代を進めて同じキューを引き継ぐ。
pub(super) enum WorkerHandle {
    Running(std::thread::JoinHandle<AttackConsumers>),
    Joined(AttackConsumers),
}

impl WorkerHandle {
    pub(super) fn is_finished(&self) -> bool {
        match self {
            Self::Running(worker) => worker.is_finished(),
            Self::Joined(_) => true,
        }
    }

    pub(super) fn join(self) -> std::thread::Result<AttackConsumers> {
        match self {
            Self::Running(worker) => worker.join(),
            Self::Joined(consumers) => Ok(consumers),
        }
    }
}

impl AttackRuntime {
    pub(super) fn stop_worker_for_test(&self) {
        let mut slot = self.worker.lock().unwrap();
        let Some(WorkerHandle::Running(worker)) = slot.take() else {
            panic!("expected an active ATTACK worker");
        };
        assert!(self.worker_running.load(Ordering::Acquire));
        self.shutdown.store(true, Ordering::Release);
        self.wake.1.notify_all();
        let (tx, rx) = std::sync::mpsc::channel();
        let waiter = std::thread::spawn(move || {
            let _ = tx.send(worker.join());
        });
        let consumers = rx
            .recv_timeout(Duration::from_secs(4))
            .expect("ATTACK worker did not stop")
            .expect("ATTACK worker panicked");
        waiter.join().unwrap();
        assert!(!self.worker_running.load(Ordering::Acquire));
        *slot = Some(WorkerHandle::Joined(consumers));
    }
}

#[derive(Default)]
pub(super) struct Receipt {
    audio_end: AtomicU8,
    completed: AtomicU64,
    drained_band_passes: AtomicU64,
    revision: AtomicU64,
    event: (Mutex<()>, Condvar),
}
pub(super) struct Completion<'a>(&'a Receipt);
impl Receipt {
    pub(super) fn set_audio_end(&self, ended: bool) {
        self.audio_end
            .store(if ended { 2 } else { 1 }, Ordering::Release);
    }
    pub(super) fn audio_end(&self) -> Option<bool> {
        match self.audio_end.load(Ordering::Acquire) {
            1 => Some(false),
            2 => Some(true),
            _ => None,
        }
    }

    pub(super) fn begin(&self) -> Completion<'_> {
        Completion(self)
    }
    pub(super) fn notify(&self) {
        let _guard = self.event.0.lock().unwrap();
        self.revision.fetch_add(1, Ordering::Release);
        self.event.1.notify_all();
    }
    pub(super) fn notify_drained_band_pass(&self) {
        self.drained_band_passes.fetch_add(1, Ordering::Release);
        self.notify();
    }

    fn wait(&self, ready: impl FnMut() -> bool) {
        self.wait_with_timeout(Duration::from_secs(60), ready);
    }
    pub(super) fn wait_with_timeout(&self, limit: Duration, ready: impl FnMut() -> bool) {
        assert!(
            self.try_wait_with_timeout(limit, ready),
            "ATTACK worker did not complete fixture work"
        );
    }

    pub(super) fn try_wait_with_timeout(
        &self,
        limit: Duration,
        mut ready: impl FnMut() -> bool,
    ) -> bool {
        let guard = self.event.0.lock().unwrap();
        let (guard, timeout) = self
            .event
            .1
            .wait_timeout_while(guard, limit, |_| !ready())
            .unwrap();
        drop(guard);
        !timeout.timed_out() || ready()
    }
}
impl Drop for Completion<'_> {
    fn drop(&mut self) {
        self.0.completed.fetch_add(1, Ordering::Release);
        self.0.notify();
    }
}
impl AttackRuntime {
    pub(crate) fn set_audio_end_for_test(&self, ended: bool) {
        self.test_receipt.set_audio_end(ended);
    }

    pub(crate) fn wait_for_input_for_test(&self) {
        self.wait_for_input_with_timeout_for_test(Duration::from_secs(60));
    }

    pub(super) fn wait_for_input_with_timeout_for_test(&self, limit: Duration) {
        let target = self.pushed_blocks.load(Ordering::Acquire);
        self.test_receipt.wait_with_timeout(limit, || {
            self.test_receipt.completed.load(Ordering::Acquire) >= target
        });
    }
    pub(crate) fn wait_for_drained_band_pass_for_test(&self, limit: Duration) {
        let before = self
            .test_receipt
            .drained_band_passes
            .load(Ordering::Acquire);
        self.test_receipt.wait_with_timeout(limit, || {
            // At most one pass was already in flight when we took the baseline.
            self.test_receipt
                .drained_band_passes
                .load(Ordering::Acquire)
                .wrapping_sub(before)
                >= 2
        });
    }

    pub(crate) fn wait_for_cycle_for_test(&self) {
        let before = self.test_receipt.revision.load(Ordering::Acquire);
        self.test_receipt
            .wait(|| self.test_receipt.revision.load(Ordering::Acquire) != before);
    }
    pub(crate) fn wait_for_state_for_test(&self, ready: impl FnMut() -> bool) {
        self.test_receipt.wait(ready);
    }
}

#[test]
fn an_idle_notification_cannot_stand_in_for_the_expected_publication() {
    let receipt = Receipt::default();
    receipt.notify();
    assert!(!receipt.try_wait_with_timeout(Duration::ZERO, || {
        receipt.completed.load(Ordering::Acquire) >= 1
    }));
    drop(receipt.begin());
    assert!(receipt.try_wait_with_timeout(Duration::ZERO, || {
        receipt.completed.load(Ordering::Acquire) >= 1
    }));
}
