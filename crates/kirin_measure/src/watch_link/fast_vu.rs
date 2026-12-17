use super::{meter_display::unix_ms, WatchMetadata};
use std::{
    fs::{OpenOptions, TryLockError},
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, AtomicU64, Ordering::SeqCst},
        Arc, Mutex, OnceLock,
    },
    thread::{self, JoinHandle},
    time::{Duration, Instant, SystemTime},
};

const TICK: Duration = Duration::from_millis(25);
const MAX_SAMPLE: Duration = Duration::from_millis(75);
const MAX_ROUTE: Duration = Duration::from_millis(250);

// Single audio producer, fixed-width atomics; readers try once and never spin.
#[derive(Default)]
pub(super) struct LiveVu {
    pub(super) wanted: AtomicU64,
    clock: OnceLock<extern "C" fn() -> u64>,
    seq: AtomicU64,
    ns: AtomicU64,
    channels: AtomicU64,
    values: [AtomicU64; 5],
}

impl LiveVu {
    pub(super) fn bind_clock(&self, clock: extern "C" fn() -> u64) {
        let _ = self.clock.set(clock);
    }

    pub(super) fn publish(&self, ns: u64, channels: u8, values: [f64; 5]) {
        self.seq.fetch_add(1, SeqCst);
        self.ns.store(ns, SeqCst);
        self.channels.store(u64::from(channels), SeqCst);
        for (field, value) in self.values.iter().zip(values) {
            field.store(value.to_bits(), SeqCst);
        }
        self.seq.fetch_add(1, SeqCst);
    }

    fn sample_age(&self, ns: u64) -> Option<Duration> {
        let clock = self.clock.get()?;
        let age = Duration::from_nanos(clock().checked_sub(ns)?);
        (ns != 0 && age < MAX_SAMPLE).then_some(age)
    }

    fn read(&self, route: &Route, wall: SystemTime) -> Option<Wire> {
        let seq = self.seq.load(SeqCst);
        if seq & 1 != 0 || seq <= route.after_seq {
            return None;
        }
        let ns = self.ns.load(SeqCst);
        let channels = self.channels.load(SeqCst) as usize;
        let [l, r, dl, dr, ahead] = self
            .values
            .each_ref()
            .map(|value| f64::from_bits(value.load(SeqCst)));
        if self.seq.load(SeqCst) != seq || ns == 0 || !(1..=2).contains(&channels) {
            return None;
        }
        let age = self.sample_age(ns)?;
        if ![l, r, dl, dr, ahead].iter().all(|v| v.is_finite()) || ahead < 0.0 {
            return None;
        }
        let sampled_at_ms = unix_ms(wall.checked_sub(age)?)?;
        Some(Wire {
            v: 1,
            source_ns: ns,
            owner: route.owner.to_string(),
            seq: seq / 2,
            sampled_at_ms,
            channels,
            ahead_seconds: ahead,
            position: [Some(l), (channels == 2).then_some(r)],
            velocity: [Some(dl), (channels == 2).then_some(dr)],
        })
    }
}

#[derive(serde::Serialize)]
struct Wire {
    v: u8,
    #[serde(skip)]
    source_ns: u64,
    owner: String,
    seq: u64,
    sampled_at_ms: u64,
    channels: usize,
    // Audio horizon relative to the callback origin.
    ahead_seconds: f64,
    // Linear moving-coil state after sine calibration; do not rectify/calibrate again.
    position: [Option<f64>; 2],
    // Change per second in the same calibrated linear units.
    velocity: [Option<f64>; 2],
}

#[derive(Clone)]
struct Route {
    path: PathBuf,
    lease_marker: PathBuf,
    owner: uuid::Uuid,
    format: u64,
    after_seq: u64,
    checked: Instant,
}

impl Route {
    fn live_lease(&self) -> bool {
        // The ordinary inventory can retain a row on inspection error. This
        // optional high-rate writer needs affirmative current lock evidence.
        OpenOptions::new()
            .read(true)
            .write(true)
            .open(&self.lease_marker)
            .is_ok_and(|file| matches!(file.try_lock(), Err(TryLockError::WouldBlock)))
    }

    fn fresh(&self, now: Instant) -> bool {
        now.saturating_duration_since(self.checked) < MAX_ROUTE
    }
}

pub(super) struct Sources<'a> {
    pub(super) signal: Option<&'a Arc<crate::SignalStateWord>>,
    pub(super) tracker: Option<&'a Arc<crate::record_take::RecordTakeTracker>>,
    pub(super) audition: Option<&'a Arc<AtomicBool>>,
}

struct Shared {
    route: Mutex<Option<Route>>,
    closed: AtomicBool,
    token: u64,
}

impl Default for Shared {
    fn default() -> Self {
        static TOKEN: AtomicU64 = AtomicU64::new(1);
        Self {
            route: Mutex::default(),
            closed: AtomicBool::new(false),
            token: TOKEN.fetch_add(1, SeqCst),
        }
    }
}
fn disarm(meta: &WatchMetadata, token: u64) {
    let _ = meta
        .fast_vu
        .wanted
        .compare_exchange(token, 0, SeqCst, SeqCst);
}

#[derive(Default)]
pub(super) struct Sidecar {
    shared: Arc<Shared>,
    worker: Option<JoinHandle<()>>,
}

impl Sidecar {
    pub(super) fn maintain(
        &mut self,
        watch: &Path,
        owner: &str,
        meta: &Arc<WatchMetadata>,
        sources: Sources<'_>,
        admitted: bool,
    ) {
        let (Some(signal), Some(tracker)) = (sources.signal, sources.tracker) else {
            return;
        };
        let route = (|| {
            let parent = watch.parent()?;
            let lease_marker = crate::watch_snapshot_lease::owner_marker_path(parent, owner)?;
            let owner = uuid::Uuid::parse_str(owner).ok()?;
            (admitted && meta.fast_vu.clock.get().is_some()).then(|| Route {
                path: lease_marker.with_extension("vu.json"),
                lease_marker,
                owner,
                format: meta.format_scope.load(SeqCst),
                after_seq: meta.fast_vu.seq.load(SeqCst),
                checked: Instant::now(),
            })
        })();
        if let Ok(mut binding) = self.shared.route.lock() {
            let mut route = route;
            if let Some((next, old)) = route
                .as_mut()
                .zip(binding.as_ref())
                .filter(|(next, old)| next.path == old.path && next.format == old.format)
            {
                next.after_seq = old.after_seq;
            }
            *binding = route;
            if binding.is_none() {
                disarm(meta, self.shared.token);
            } else if self.worker.is_some() {
                meta.fast_vu.wanted.fetch_max(self.shared.token, SeqCst);
            }
            if binding.is_none() || self.worker.is_some() {
                return;
            }
        } else {
            return;
        }
        let shared = Arc::clone(&self.shared);
        let slot_owner = Arc::clone(meta);
        let token = self.shared.token;
        let audition = sources.audition.cloned();
        let signal = Arc::clone(signal);
        let tracker = Arc::clone(tracker);
        self.worker = thread::Builder::new()
            .name("hypha-watch-vu".into())
            .spawn(move || run(shared, slot_owner, signal, tracker, audition))
            .ok();
        if self.worker.is_some() {
            meta.fast_vu.wanted.fetch_max(token, SeqCst);
        }
    }
}

impl Drop for Sidecar {
    fn drop(&mut self) {
        // Only the non-RT Watch writer/control may own or drop this worker.
        // No plugin/Rust/clock code can be used after that owner is destroyed.
        self.shared.closed.store(true, SeqCst);
        if let Some(worker) = self.worker.take() {
            worker.thread().unpark();
            let _ = worker.join();
        }
    }
}

fn safe_mode(signal: crate::SignalState, offline: bool, blind: bool, audition: bool) -> bool {
    signal == crate::SignalState::Active && !offline && !blind && !audition
}

fn same_written(written: Option<&(PathBuf, u64, u64)>, route: &Route, seq: u64) -> bool {
    written.is_some_and(|(path, format, old)| {
        path == &route.path && *format == route.format && *old == seq
    })
}

fn next_wait(bound: bool, elapsed: Duration) -> Duration {
    let target = if bound {
        TICK
    } else {
        Duration::from_millis(100)
    };
    target.saturating_sub(elapsed).max(Duration::from_millis(1))
}

#[cfg(test)]
#[path = "fast_vu_sidecar_tests.rs"]
mod tests;

fn run(
    shared: Arc<Shared>,
    meta: Arc<WatchMetadata>,
    signal: Arc<crate::SignalStateWord>,
    tracker: Arc<crate::record_take::RecordTakeTracker>,
    audition: Option<Arc<AtomicBool>>,
) {
    let mut written: Option<(PathBuf, u64, u64)> = None;
    while !shared.closed.load(SeqCst) {
        let lap = Instant::now();
        let binding = shared.route.lock().ok().and_then(|binding| binding.clone());
        let allowed = || {
            !shared.closed.load(SeqCst)
                && meta.fast_vu.wanted.load(SeqCst) == shared.token
                && safe_mode(
                    crate::load_signal_state(&signal),
                    tracker.watch_block_is_offline(),
                    meta.blind_barrier.load(SeqCst),
                    audition.as_ref().is_some_and(|flag| flag.load(SeqCst)),
                )
        };
        let next = binding.as_ref().and_then(|r| {
            (r.fresh(lap)
                && r.format == meta.format_scope.load(SeqCst)
                && allowed()
                && r.live_lease())
            .then(|| meta.fast_vu.read(r, SystemTime::now()))
            .flatten()
            .map(|wire| (r, wire))
        });
        let next_path = next.as_ref().map(|(route, _)| &route.path);
        if let Some((path, _, _)) = written.take_if(|(path, _, _)| Some(&*path) != next_path) {
            let _ = std::fs::remove_file(path);
        }
        if let Some((r, wire)) = next {
            if !same_written(written.as_ref(), r, wire.seq) {
                let publish = || {
                    let still_bound = shared.route.lock().is_ok_and(|current| {
                        current.as_ref().is_some_and(|current| {
                            current.path == r.path
                                && current.format == r.format
                                && current.after_seq == r.after_seq
                                && current.fresh(Instant::now())
                        })
                    });
                    still_bound
                        && allowed()
                        && r.format == meta.format_scope.load(SeqCst)
                        && meta.fast_vu.channels.load(SeqCst) != 0
                        && meta.fast_vu.sample_age(wire.source_ns).is_some()
                        && r.live_lease()
                };
                if publish()
                    && serde_json::to_vec(&wire).is_ok_and(|bytes| {
                        crate::atomic_file::write_bytes_atomic_if(&r.path, &bytes, publish).is_ok()
                    })
                {
                    written = Some((r.path.clone(), r.format, wire.seq));
                }
            }
        }
        thread::park_timeout(next_wait(binding.is_some(), lap.elapsed()));
    }
    disarm(&meta, shared.token);
    if let Some((path, _, _)) = written {
        let _ = std::fs::remove_file(path);
    }
}
