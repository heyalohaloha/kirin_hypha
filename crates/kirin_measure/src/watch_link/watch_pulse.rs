//! Only non-audio workers ring this doorbell, and only on an edge: a changed
//! signal state, a stop, or the first needle of a file. The owner reads the
//! current signal and shelf again; the bit carries neither a value nor permission.
use super::WatchMetadata;
use std::sync::{
    atomic::{AtomicBool, Ordering},
    Arc, Mutex, Weak,
};
use std::thread::{self, Thread};
use std::time::{Duration, Instant};

pub(crate) struct WatchPulse {
    io: Mutex<Thread>,
    meta: Weak<WatchMetadata>,
    pending: AtomicBool,
}

impl WatchPulse {
    pub(super) fn new(meta: &Arc<WatchMetadata>) -> Self {
        Self {
            io: Mutex::new(thread::current()),
            meta: Arc::downgrade(meta),
            pending: AtomicBool::new(false),
        }
    }

    // The FFI restart closure retains LocalWatchDisplay and the fast writer.
    // Both must wake the new IO thread, even after the original thread exited.
    pub(super) fn bind_current(&self) {
        if let Ok(mut io) = self.io.lock() {
            *io = thread::current();
            self.pending.store(false, Ordering::Release);
        }
    }

    fn enabled(&self) -> bool {
        self.meta.upgrade().is_some_and(|m| m.live_vu_wanted())
    }

    pub(super) fn state_changed(&self) {
        if self.enabled() && !self.pending.swap(true, Ordering::AcqRel) {
            if let Ok(io) = self.io.try_lock() {
                io.unpark();
            }
        }
    }

    pub(super) fn take(&self) -> bool {
        self.pending.swap(false, Ordering::AcqRel) && self.enabled()
    }

    /// Between two ordinary 100 ms cycles only an edge is written: a changed signal state, a stop,
    /// or the first needle. Writing the whole text for every VU sample cost 92 writes a second
    /// (2026-12-24); no reader needs that. A pulse may arrive during the ordinary cycle, so its
    /// token and the original control/Record deadline are kept, even across spurious returns.
    /// Returns the edges it wrote.
    pub(crate) fn wait(
        pulse: Option<&Self>,
        budget: Duration,
        shutdown: &AtomicBool,
        mut write: impl FnMut(),
    ) -> u32 {
        let deadline = Instant::now() + budget;
        let mut edges = 0;
        while !shutdown.load(Ordering::Relaxed) {
            let now = Instant::now();
            if now >= deadline {
                break;
            }
            if pulse.is_some_and(Self::take) {
                edges += 1;
                write();
            } else {
                thread::park_timeout(deadline.saturating_duration_since(now));
            }
        }
        edges
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn io_restart_retargets_the_same_writer_and_discards_old_requests() {
        let metadata = Arc::new(WatchMetadata::default());
        metadata.fast_vu.wanted.store(1, Ordering::Release);
        let display = super::super::LocalWatchDisplay::new(None, metadata, 2);
        let pulse = display.bind_pulse();
        pulse.state_changed();
        let replacement = thread::scope(|scope| {
            scope
                .spawn(|| {
                    let bound = display.bind_pulse();
                    assert!(Arc::ptr_eq(&pulse, &bound));
                    assert!(!bound.take());
                    thread::current().id()
                })
                .join()
                .unwrap()
        });
        assert_eq!(pulse.io.lock().unwrap().id(), replacement);
        assert_ne!(replacement, thread::current().id());
    }

    #[test]
    fn edges_collapse_into_one_request_and_end_with_the_live_vu() {
        let metadata = Arc::new(WatchMetadata::default());
        let pulse = WatchPulse::new(&metadata);
        pulse.state_changed();
        assert!(!pulse.take(), "nobody asked for the live VU");
        metadata.fast_vu.wanted.store(1, Ordering::Release);
        pulse.state_changed();
        pulse.state_changed();
        assert!(pulse.take());
        assert!(!pulse.take(), "one edge, one write");
        pulse.state_changed();
        metadata.fast_vu.wanted.store(0, Ordering::Release);
        assert!(!pulse.take());
    }

    #[test]
    fn a_ring_ends_the_wait_and_a_silent_one_lasts_to_its_end() {
        let metadata = Arc::new(WatchMetadata::default());
        let pulse = WatchPulse::new(&metadata);
        let shutdown = AtomicBool::new(false);
        // Nobody asked for the live VU: the ring changes nothing.
        pulse.state_changed();
        let quiet = Duration::from_millis(100);
        let begun = Instant::now();
        let edges = WatchPulse::wait(Some(&pulse), quiet, &shutdown, || unreachable!());
        assert_eq!(edges, 0);
        assert!(begun.elapsed() >= quiet);
        metadata.fast_vu.wanted.store(1, Ordering::Release);
        let begun = Instant::now();
        let edges = thread::scope(|scope| {
            scope.spawn(|| pulse.state_changed());
            WatchPulse::wait(Some(&pulse), Duration::from_secs(60), &shutdown, || {
                shutdown.store(true, Ordering::Relaxed);
            })
        });
        assert_eq!(edges, 1);
        assert!(begun.elapsed() < Duration::from_secs(30));
    }
}
