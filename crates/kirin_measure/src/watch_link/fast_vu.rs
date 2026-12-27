use super::{fast_vu_v2_contract as v2, meter_display::unix_ms, WatchMetadata};
use crate::watch_snapshot_lease::watch_bus::{Demand, NeedleRoute, NeedleSource};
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

// Isolated Windows scheduling experiment. Neither period promises wake
// timing or file latency; never request a process-wide timer-resolution change.
#[cfg(target_os = "windows")]
const TICK: Duration = Duration::from_millis(12);
#[cfg(not(target_os = "windows"))]
const TICK: Duration = Duration::from_millis(16);
const ACTIVE_TICK: Duration = Duration::from_millis(12);
// A long callback can arrive just after a probe. Look for it sooner without
// turning small blocks into 250 file replacements per second.
const LONG_PROBE: Duration = Duration::from_millis(4);
// Between two files of short blocks: 45 to 50 new needle values a second.
const WRITE_REST: Duration = Duration::from_millis(20);
const BATCH_POINTS: usize = 8;
// A small slot of the bus (1024) without its 16 byte head. The OS v1 reader takes files up to 1024.
const MAX_WIRE_BYTES: usize = 1008;
const MAX_SAMPLE: Duration = Duration::from_millis(75);
const MAX_ROUTE: Duration = Duration::from_millis(250);

// Single audio producer, fixed-width atomics; readers try once and never spin.
#[derive(Default)]
pub(super) struct LiveVu {
    pub(super) wanted: AtomicU64,
    clock: OnceLock<extern "C" fn() -> u64>,
    tap_clock: OnceLock<extern "C" fn() -> u64>,
    seq: AtomicU64,
    ns: AtomicU64,
    measured_ns: AtomicU64,
    stopped: AtomicBool,
    channels: AtomicU64,
    values: [AtomicU64; 5],
    batch_origin: AtomicU64,
    batch_count: AtomicU64,
    batch_points: [[AtomicU64; 5]; BATCH_POINTS],
    pub(super) large: v2::LargeSlot,
}

impl LiveVu {
    pub(super) fn bind_clock(&self, clock: extern "C" fn() -> u64) {
        let _ = self.clock.set(clock);
    }

    pub(super) fn bind_realtime_clock(&self, clock: extern "C" fn() -> u64) {
        // Never upgrade a legacy registration or combine two time bases.
        if self.clock.set(clock).is_ok() {
            let _ = self.tap_clock.set(clock);
        }
    }

    pub(super) fn publish(&self, ns: u64, channels: u8, values: [f64; 5]) {
        self.publish_batch(ns, channels, values, 0, &[]);
    }

    pub(super) fn stop(&self, ns: u64) {
        let measured = self.tap_clock.get().map_or(0, |clock| clock());
        self.seq.fetch_add(1, SeqCst);
        self.ns.store(ns, SeqCst);
        self.channels.store(0, SeqCst);
        self.batch_count.store(0, SeqCst);
        self.measured_ns.store(measured, SeqCst);
        self.stopped.store(ns != 0 && measured >= ns, SeqCst);
        self.seq.fetch_add(1, SeqCst);
    }

    pub(super) fn publish_batch(
        &self,
        ns: u64,
        channels: u8,
        values: [f64; 5],
        origin: u64,
        points: &[[i32; 5]],
    ) {
        // Same process-monotonic clock as ingress. Capture completion at the
        // tap handoff, before copying the bounded batch. No wall time on RT.
        let measured = self.tap_clock.get().map_or(0, |clock| clock());
        self.seq.fetch_add(1, SeqCst);
        self.stopped.store(false, SeqCst);
        self.measured_ns.store(measured, SeqCst);
        let valid = ns != 0
            && origin != 0
            && origin <= ns
            && (1..=2).contains(&channels)
            && points.len() <= BATCH_POINTS
            && values[4].is_finite();
        let count = if valid { points.len() } else { 0 };
        self.batch_origin
            .store(if count > 0 { origin } else { 0 }, SeqCst);
        self.batch_count.store(count as u64, SeqCst);
        for (point, fields) in points.iter().take(count).zip(self.batch_points.iter()) {
            for (sample, field) in point.iter().zip(fields) {
                field.store(u64::from(*sample as u32), SeqCst);
            }
        }
        self.ns.store(ns, SeqCst);
        self.channels.store(u64::from(channels), SeqCst);
        for (field, value) in self.values.iter().zip(values) {
            field.store(value.to_bits(), SeqCst);
        }
        self.seq.fetch_add(1, SeqCst);
    }

    fn age_of(&self, ns: u64) -> Option<Duration> {
        let age = Duration::from_nanos(self.clock.get()?().checked_sub(ns)?);
        (ns != 0).then_some(age)
    }

    fn sample_age(&self, ns: u64) -> Option<Duration> {
        self.age_of(ns).filter(|age| *age < MAX_SAMPLE)
    }

    fn read(&self, route: &Route, wall: SystemTime) -> Option<Wire> {
        let seq = self.seq.load(SeqCst);
        if seq & 1 != 0 || seq <= route.after_seq {
            return None;
        }
        let ns = self.ns.load(SeqCst);
        let measured_ns = self.measured_ns.load(SeqCst);
        let channels = self.channels.load(SeqCst) as usize;
        let [l, r, dl, dr, ahead] = self
            .values
            .each_ref()
            .map(|value| f64::from_bits(value.load(SeqCst)));
        let origin = self.batch_origin.load(SeqCst);
        let count = self.batch_count.load(SeqCst) as usize;
        let mut samples = [[0_i32; 5]; BATCH_POINTS];
        if count > BATCH_POINTS {
            return None;
        }
        for (point, fields) in samples.iter_mut().take(count).zip(self.batch_points.iter()) {
            for (sample, field) in point.iter_mut().zip(fields) {
                *sample = field.load(SeqCst) as u32 as i32;
            }
        }
        if self.seq.load(SeqCst) != seq || ns == 0 || !(1..=2).contains(&channels) {
            return None;
        }
        let age = self.sample_age(ns)?;
        if ![l, r, dl, dr, ahead].iter().all(|v| v.is_finite()) || ahead < 0.0 {
            return None;
        }
        let sampled_at_ms = unix_ms(wall.checked_sub(age)?)?;
        let batch_age = if count > 0 {
            self.sample_age(origin)
        } else {
            None
        };
        let batch = batch_age.and_then(|batch_age| {
            let age_at_projection_us = u32::try_from(batch_age.as_micros()).ok()?;
            let origin_before_snapshot_us = u32::try_from(ns.checked_sub(origin)? / 1_000).ok()?;
            let end = (ahead * 1_000_000.0).min(1_000_000.0) as i32;
            let mut previous = 0;
            for [offset, left, right, vl, vr] in samples[..count].iter().copied() {
                if offset <= previous
                    || offset >= end
                    || !(0..=640_000).contains(&left)
                    || !(0..=640_000).contains(&right)
                    || vl.unsigned_abs() > 100_000_000
                    || vr.unsigned_abs() > 100_000_000
                    || (channels == 1 && (right != 0 || vr != 0))
                {
                    return None;
                }
                previous = offset;
            }
            Some(WireBatch {
                origin_before_snapshot_us,
                age_at_projection_us,
                points: samples[..count].to_vec(),
            })
        });
        Some(Wire {
            v: 1,
            source_ns: ns,
            measured_ns,
            owner: route.owner.to_string(),
            seq: seq / 2,
            sampled_at_ms,
            channels,
            ahead_seconds: ahead,
            position: [Some(l), (channels == 2).then_some(r)],
            velocity: [Some(dl), (channels == 2).then_some(dr)],
            batch,
        })
    }
}

#[derive(serde::Serialize)]
struct Wire {
    v: u8,
    #[serde(skip)]
    source_ns: u64,
    #[serde(skip)]
    measured_ns: u64,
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
    #[serde(skip_serializing_if = "Option::is_none")]
    batch: Option<WireBatch>,
}

#[derive(serde::Serialize)]
struct WireBatch {
    // Both clocks stay local; no remote wall-clock or fabricated observations.
    origin_before_snapshot_us: u32,
    age_at_projection_us: u32,
    points: Vec<[i32; 5]>,
}

fn encode_v1_with_optional_batch(wire: &Wire) -> Option<Vec<u8>> {
    let bytes = serde_json::to_vec(wire).ok()?;
    if bytes.len() <= MAX_WIRE_BYTES {
        return Some(bytes);
    }
    let mut legacy = serde_json::to_value(wire).ok()?;
    let _ = legacy.as_object_mut()?.remove("batch")?;
    let legacy = serde_json::to_vec(&legacy).ok()?;
    (legacy.len() <= MAX_WIRE_BYTES).then_some(legacy)
}

#[derive(Clone)]
struct Route {
    path: PathBuf,
    lease_marker: PathBuf,
    owner: uuid::Uuid,
    format: u64,
    after_seq: u64,
    checked: Instant,
    v2: Option<v2::V2Scope>,
    freq: Option<fast_freq::Source>,
    space: Option<fast_space::Source>,
    /// Absent: this instance has no place on the bus and keeps to its files.
    demand: Option<Demand>,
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
    pub(super) pulse: Option<&'a Arc<super::WatchPulse>>,
    pub(super) signal: Option<&'a Arc<crate::SignalStateWord>>,
    pub(super) tracker: Option<&'a Arc<crate::record_take::RecordTakeTracker>>,
    pub(super) audition: Option<&'a Arc<AtomicBool>>,
    pub(super) v2: Option<v2::V2Scope>,
    pub(super) freq: Option<fast_freq::Source>,
    pub(super) space: Option<fast_space::Source>,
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

// Message thread only. Remove the old format/sequence binding as soon as
// its route inputs are missing, not on the next lease heartbeat.
fn withdraw_fast_vu_route<T>(binding: &Mutex<Option<T>>) -> bool {
    binding.lock().is_ok_and(|mut route| route.take().is_some())
}

#[derive(Default)]
pub(super) struct Sidecar {
    post_trace: OnceLock<Option<Mutex<VuQaTrace>>>,
    shared: Arc<Shared>,
    worker: Option<JoinHandle<()>>,
    needle: Option<Arc<dyn NeedleSource>>,
    demand: Option<Demand>,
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
            // This path is not a benign writer overlap: a required source is
            // missing. Publish revocation even if the route lock is poisoned.
            disarm(meta, self.shared.token);
            if withdraw_fast_vu_route(&self.shared.route) {
                if let Some(worker) = &self.worker {
                    worker.thread().unpark();
                }
            }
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
                v2: sources.v2.clone(),
                freq: sources.freq.clone(),
                space: sources.space.clone(),
                demand: self.demand.clone(),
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
            let reconfigured = match (binding.as_ref(), route.as_ref()) {
                (Some(old), Some(next)) => old.path != next.path || old.format != next.format,
                (None, None) => false,
                _ => true,
            };
            *binding = route;
            if binding.is_none() {
                disarm(meta, self.shared.token);
            } else if self.worker.is_some() {
                meta.fast_vu.wanted.fetch_max(self.shared.token, SeqCst);
            }
            // This is the non-RT route owner. Unchanged refreshes and audio
            // callbacks do not wake the writer or increase OS timer resolution.
            if let Some(worker) = &self.worker {
                drop(binding);
                if reconfigured {
                    worker.thread().unpark();
                }
                return;
            }
            if binding.is_none() {
                return;
            }
        } else {
            return;
        }
        let shared = Arc::clone(&self.shared);
        let slot_owner = Arc::clone(meta);
        let token = self.shared.token;
        let audition = sources.audition.cloned();
        let pulse = sources.pulse.cloned();
        let signal = Arc::clone(signal);
        let tracker = Arc::clone(tracker);
        self.needle = Some(Arc::new(bus::BusNeedle::new(
            Arc::clone(&shared),
            Arc::clone(meta),
            Arc::clone(&signal),
            Arc::clone(&tracker),
            audition.clone(),
            pulse.clone(),
        )));
        self.worker = thread::Builder::new()
            .name("hypha-watch-vu".into())
            .spawn(move || run(shared, slot_owner, signal, tracker, audition, pulse))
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

fn written_belongs_to_binding(written_seq: u64, after_seq: u64) -> bool {
    // The stored wire seq counts completed snapshots; the raw seqlock counts two per publish.
    written_seq > after_seq / 2
}

fn next_wait(bound: bool, elapsed: Duration) -> Option<Duration> {
    // There is no file or audio work while detached. The non-RT owner
    // unparks on every binding transition and on Drop; park's pending
    // token covers the transition between loading the route and sleeping.
    bound.then(|| TICK.saturating_sub(elapsed).max(Duration::from_millis(1)))
}

fn next_wait_for_sample(bound: bool, live_sample: bool, elapsed: Duration) -> Option<Duration> {
    // No fresh sample: preserve the original quiet-bound or detached behavior.
    if bound && live_sample {
        Some(
            ACTIVE_TICK
                .saturating_sub(elapsed)
                .max(Duration::from_millis(1)),
        )
    } else {
        next_wait(bound, elapsed)
    }
}

#[cfg(test)]
#[path = "fast_vu_sidecar_tests.rs"]
mod tests;

// The sidecar worker alone may retry once if its first read overlapped an
// audio publication. Keep the original strict read, validation and deadline.
fn read_at_most_twice_after_writer_overlap<T>(
    version: impl Fn() -> u64,
    mut read: impl FnMut() -> Option<T>,
) -> Option<T> {
    let before = version();
    let result = read();
    if result.is_none() {
        let after = version();
        if (before & 1 != 0 || after != before) && after & 1 == 0 {
            return read();
        }
    }
    result
}

include!("fast_vu_qa_trace.rs");
include!("fast_vu_dispatch.rs");
include!("fast_vu_post.rs");

#[path = "fast_vu_bus.rs"]
mod bus;
#[path = "fast_freq.rs"]
mod fast_freq;
#[path = "fast_space.rs"]
mod fast_space;
#[path = "fast_vu_hold.rs"]
mod hold;
#[path = "vu_commit_reason.rs"]
mod vu_commit_reason;
include!("fast_vu_worker.rs");
