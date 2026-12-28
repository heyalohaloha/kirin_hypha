// Keep the short-block rate and quiet/withdrawn budgets. Long callbacks are
// already batched, so earlier probes do not increase their publication count.
//
// `rest` follows a completed write of a block without interior points. Replacing the
// file for every 10 ms block cost twice the file work and showed nothing more: a
// reader takes at most 60 values a second. The next lap reads the newest value,
// never a queued one. `ahead` cannot tell a short block: a host that renders in
// bursts reports 20 ms ahead with 512-sample blocks.
fn dispatch_wait(
    bound: bool,
    live: bool,
    rest: bool,
    ahead: f64,
    elapsed: Duration,
) -> Option<Duration> {
    if bound && live && rest {
        Some(
            WRITE_REST
                .saturating_sub(elapsed)
                .max(Duration::from_millis(1)),
        )
    } else if bound && live && ahead >= ACTIVE_TICK.as_secs_f64() {
        Some(
            LONG_PROBE
                .saturating_sub(elapsed)
                .max(Duration::from_millis(1)),
        )
    } else {
        next_wait_for_sample(bound, live, elapsed)
    }
}

// A 15.6 ms system timer already spaces the writes. Resting on top of it would
// round 20 ms up to 31 ms, so the worker rests only after a wait that was on time.
fn woke_late(asked: Duration, took: Duration) -> bool {
    took > asked + Duration::from_millis(3)
}

// The first needle of a file rings the POST. While that write keeps failing every lap would
// ring again, so ring at once and then 100, 200, 400, 800 ms and one second apart.
#[derive(Default)]
struct FirstNeedleRing {
    next: Option<Instant>,
    gap: Duration,
}

impl FirstNeedleRing {
    fn due(&mut self, now: Instant) -> bool {
        if self.next.is_some_and(|at| now < at) {
            return false;
        }
        self.gap = (self.gap * 2).clamp(Duration::from_millis(100), Duration::from_secs(1));
        self.next = Some(now + self.gap);
        true
    }
}

#[derive(Default)]
struct FileTimes {
    flushed: std::cell::Cell<u64>,
    published: u64,
    unix_ms: u64,
}

impl FileTimes {
    // write_bytes_atomic_if checks the guard after write_all/flush and
    // immediately before rename. The rename itself is the file watcher
    // notification. Its return does not imply delivery to another process.
    fn commit(
        &mut self,
        path: &Path,
        bytes: &[u8],
        current: impl Fn() -> bool,
        stamp: impl Fn() -> u64,
    ) -> Result<(), &'static str> {
        let result = vu_commit_reason::classify(
            || {
                self.flushed.set(stamp());
                current()
            },
            |guard| crate::atomic_file::write_bytes_atomic_if(path, bytes, guard),
        );
        self.published = stamp();
        if result.is_ok() && self.published != 0 {
            self.unix_ms = unix_ms(SystemTime::now()).unwrap_or(0);
        }
        result
    }
}

#[cfg(test)]
#[path = "fast_vu_dispatch_tests.rs"]
mod dispatch_tests;
