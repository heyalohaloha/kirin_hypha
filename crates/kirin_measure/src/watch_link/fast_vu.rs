use super::{meter_display::unix_ms, WatchMetadata};
use std::{
    path::PathBuf,
    sync::{
        atomic::{AtomicBool, AtomicU64, Ordering::SeqCst},
        Arc, Mutex, OnceLock,
    },
    thread,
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
        let clock = self.clock.get()?;
        let age = Duration::from_nanos(clock().checked_sub(ns)?);
        if age >= MAX_SAMPLE || ![l, r, dl, dr, ahead].iter().all(|v| v.is_finite()) || ahead < 0.0
        {
            return None;
        }
        let sampled_at_ms = unix_ms(wall.checked_sub(age)?)?;
        Some(Wire {
            v: 1,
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
    owner: String,
    seq: u64,
    sampled_at_ms: u64,
    channels: usize,
    ahead_seconds: f64,         // Audio horizon relative to the callback origin.
    position: [Option<f64>; 2], // Linear rectified amplitudes; not meter_display/1 dBFS.
    velocity: [Option<f64>; 2], // Linear units per second, same moving-coil state.
}

#[derive(Clone)]
struct Route {
    path: PathBuf,
    owner: uuid::Uuid,
    format: u64,
    after_seq: u64,
    checked: Instant,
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
    started: bool,
}

impl Sidecar {
    #[allow(clippy::too_many_arguments)]
    pub(super) fn maintain(
        &mut self,
        watch: &std::path::Path,
        owner: &str,
        meta: &Arc<WatchMetadata>,
        signal: Option<&Arc<crate::SignalStateWord>>,
        tracker: Option<&Arc<crate::record_take::RecordTakeTracker>>,
        audition: Option<&Arc<AtomicBool>>,
        admitted: bool,
    ) {
        let (Some(signal), Some(tracker)) = (signal.cloned(), tracker.cloned()) else {
            return;
        };
        let route = (|| {
            let owner = uuid::Uuid::parse_str(owner).ok()?;
            let parent = watch.parent()?;
            (admitted && meta.fast_vu.clock.get().is_some()).then(|| Route {
                path: parent
                    .join(".watch_owners")
                    .join(format!("{owner}.vu.json")),
                owner,
                format: meta.format_scope.load(SeqCst),
                after_seq: meta.fast_vu.seq.load(SeqCst),
                checked: Instant::now(),
            })
        })();
        if let Ok(mut binding) = self.shared.route.lock() {
            let mut route = route;
            if let (Some(next), Some(old)) = (route.as_mut(), binding.as_ref()) {
                if next.path == old.path && next.format == old.format {
                    next.after_seq = old.after_seq;
                }
            }
            *binding = route;
            if binding.is_none() {
                disarm(meta, self.shared.token);
            } else if self.started {
                meta.fast_vu.wanted.fetch_max(self.shared.token, SeqCst);
            }
            if binding.is_none() || self.started {
                return;
            }
        } else {
            return;
        }
        let shared = Arc::clone(&self.shared);
        let slot_owner = Arc::clone(meta);
        let token = self.shared.token;
        let audition = audition.cloned();
        self.started = thread::Builder::new()
            .name("hypha-watch-vu".into())
            .spawn(move || run(shared, slot_owner, signal, tracker, audition))
            .is_ok();
        if self.started {
            meta.fast_vu.wanted.fetch_max(token, SeqCst);
        }
    }
}

impl Drop for Sidecar {
    fn drop(&mut self) {
        // No waiting on a file writer during teardown. The exact lease dies independently.
        self.shared.closed.store(true, SeqCst);
    }
}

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
                && crate::load_signal_state(&signal) == crate::SignalState::Active
                && !tracker.watch_block_is_offline()
                && !meta.blind_barrier.load(SeqCst)
                && !audition.as_ref().is_some_and(|flag| flag.load(SeqCst))
        };
        let next = binding.as_ref().and_then(|r| {
            (lap.saturating_duration_since(r.checked) < MAX_ROUTE
                && r.format == meta.format_scope.load(SeqCst)
                && allowed())
            .then(|| meta.fast_vu.read(r, SystemTime::now()))
            .flatten()
            .map(|wire| (r, wire))
        });
        let next_path = next.as_ref().map(|(route, _)| &route.path);
        if written
            .as_ref()
            .is_some_and(|(path, _, _)| Some(path) != next_path)
        {
            if let Some((path, _, _)) = written.take() {
                let _ = std::fs::remove_file(path);
            }
        }
        if let Some((r, wire)) = next {
            let same = written.as_ref().is_some_and(|(path, format, seq)| {
                path == &r.path && *format == r.format && *seq == wire.seq
            });
            if !same {
                if let Ok(bytes) = serde_json::to_vec(&wire) {
                    let still_bound = shared.route.lock().is_ok_and(|current| {
                        current.as_ref().is_some_and(|current| {
                            current.path == r.path
                                && current.format == r.format
                                && current.after_seq == r.after_seq
                        })
                    });
                    if still_bound
                        && allowed()
                        && r.format == meta.format_scope.load(SeqCst)
                        && crate::atomic_file::write_bytes_atomic(&r.path, &bytes).is_ok()
                    {
                        written = Some((r.path.clone(), r.format, wire.seq));
                    }
                }
            }
        }
        let delay = if binding.is_some() {
            TICK
        } else {
            Duration::from_millis(100)
        };
        thread::sleep(
            delay
                .saturating_sub(lap.elapsed())
                .max(Duration::from_millis(1)),
        );
    }
    disarm(&meta, shared.token);
    if let Some((path, _, _)) = written {
        let _ = std::fs::remove_file(path);
    }
}
