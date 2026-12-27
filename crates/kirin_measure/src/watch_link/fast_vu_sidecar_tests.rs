use super::*;
use crate::{watch_snapshot_lease::WatchSnapshotLease, SignalState};
use std::time::UNIX_EPOCH;

const BEGIN_NS: u64 = 1_000_000_000;
static TEST_CLOCK: AtomicU64 = AtomicU64::new(BEGIN_NS);
extern "C" fn test_clock() -> u64 {
    std::panic::catch_unwind(|| TEST_CLOCK.load(SeqCst)).unwrap_or(0)
}

pub(super) fn bound(owner: &str, dir: &Path, checked: Instant) -> Route {
    let lease_marker = crate::watch_snapshot_lease::owner_marker_path(dir, owner).unwrap();
    Route {
        path: lease_marker.with_extension("vu.json"),
        lease_marker,
        owner: uuid::Uuid::parse_str(owner).unwrap(),
        format: 1,
        after_seq: 0,
        checked,
        v2: None,
        freq: None,
        space: None,
        demand: None,
    }
}

#[test]
fn distinct_seq_and_source_timestamp_after_exact_owner_rebind() {
    let dir = tempfile::tempdir().unwrap();
    let mut old_lease = WatchSnapshotLease::new();
    old_lease.bind(dir.path()).unwrap();
    let sample = LiveVu::default();
    sample.bind_clock(test_clock);
    let at = Instant::now();
    let old = bound(old_lease.owner_id(), dir.path(), at);
    let wall = UNIX_EPOCH + Duration::from_millis(1_700_000_000_000);
    let levels = [0.2, 0.4, 0.9, 0.1, 0.01];
    TEST_CLOCK.store(BEGIN_NS, SeqCst);
    sample.publish(BEGIN_NS, 2, levels);
    let one = sample.read(&old, wall).unwrap();
    assert_eq!(one.seq, 1);
    assert_eq!(one.position, [Some(0.2), Some(0.4)]);
    assert_eq!(one.velocity, [Some(0.9), Some(0.1)]);
    assert!(!same_written(None, &old, one.seq));
    let written = Some((old.path.clone(), old.format, one.seq));
    assert!(same_written(written.as_ref(), &old, one.seq));

    TEST_CLOCK.store(BEGIN_NS + 24_000_000, SeqCst);
    let duplicate = sample.read(&old, wall + Duration::from_millis(24)).unwrap();
    assert_eq!(
        (duplicate.seq, duplicate.sampled_at_ms),
        (one.seq, one.sampled_at_ms)
    );
    sample.publish(BEGIN_NS + 24_000_000, 2, levels);
    let two = sample.read(&old, wall + Duration::from_millis(24)).unwrap();
    assert_eq!(two.seq, one.seq + 1);
    assert_eq!(two.sampled_at_ms, one.sampled_at_ms + 24);
    assert!(!same_written(written.as_ref(), &old, two.seq));
    let mut next_lease = WatchSnapshotLease::new();
    next_lease.bind(dir.path()).unwrap();
    let mut next = bound(next_lease.owner_id(), dir.path(), at);
    next.after_seq = sample.seq.load(SeqCst);
    assert!(
        sample.read(&next, wall).is_none(),
        "no sample from the previous binding"
    );
    assert_ne!(next.path, old.path);
    drop(old_lease);
    assert!(!old.live_lease() && next.live_lease());

    TEST_CLOCK.store(BEGIN_NS + 30_000_000, SeqCst);
    sample.publish(BEGIN_NS + 30_000_000, 1, levels);
    let fresh = sample
        .read(&next, wall + Duration::from_millis(30))
        .unwrap();
    assert_eq!(fresh.owner, next_lease.owner_id());
    assert_eq!(fresh.position, [Some(0.2), None]);
    assert_eq!(fresh.seq, two.seq + 1);
    let serialized = serde_json::to_value(&fresh).unwrap();
    assert!(
        serialized.get("source_ns").is_none(),
        "no sender-monotonic clock in the wire"
    );
    assert!(
        serialized.get("psr_window_ms").is_none(),
        "N1825: the fast VU sidecar stays without the PSR window marker"
    );

    // Only one test uses this synthetic FFI clock. No wall sleep or race is needed.
    TEST_CLOCK.store(BEGIN_NS + 104_999_999, SeqCst);
    assert!(sample
        .read(&next, wall + Duration::from_millis(104))
        .is_some());
    TEST_CLOCK.store(BEGIN_NS + 105_000_000, SeqCst);
    assert!(sample
        .read(&next, wall + Duration::from_millis(105))
        .is_none());
    sample.publish(0, 0, [0.0; 5]); // real feedNoMeasurement / offline shape
    assert!(sample
        .read(&next, wall + Duration::from_millis(105))
        .is_none());
    TEST_CLOCK.store(BEGIN_NS + 102_000_000, SeqCst);
    sample.publish(BEGIN_NS + 104_000_000, 2, levels);
    assert!(
        sample.read(&next, wall).is_none(),
        "future callback must not refresh the needle"
    );
}

#[test]
fn revoked_or_unlocked_lease_cannot_replace_the_neighbours_own_file() {
    let dir = tempfile::tempdir().unwrap();
    let mut lease = WatchSnapshotLease::new();
    lease.bind(dir.path()).unwrap();
    let saved = bound(lease.owner_id(), dir.path(), Instant::now());
    let mut neighbour = WatchSnapshotLease::new();
    neighbour.bind(dir.path()).unwrap();
    let other = bound(neighbour.owner_id(), dir.path(), Instant::now());
    assert!(saved.live_lease() && other.live_lease());
    crate::atomic_file::write_bytes_atomic_if(&other.path, b"other", || other.live_lease())
        .unwrap();
    crate::atomic_file::write_bytes_atomic_if(&saved.path, b"first", || saved.live_lease())
        .unwrap();
    assert_eq!(std::fs::read(&saved.path).unwrap().as_slice(), b"first");
    let pending = std::cell::RefCell::new(Some(lease));
    let result = crate::atomic_file::write_bytes_atomic_if(&saved.path, b"invalid", || {
        drop(pending.borrow_mut().take()); // revoke inside the commit gate, not before taking the sample
        saved.live_lease()
    });
    assert_eq!(result.unwrap_err().kind(), std::io::ErrorKind::Interrupted);
    assert_eq!(std::fs::read(&saved.path).unwrap().as_slice(), b"first");
    assert_eq!(std::fs::read(&other.path).unwrap().as_slice(), b"other");
    assert!(!saved.live_lease());
    std::fs::write(&saved.lease_marker, b"unlocked residue").unwrap();
    assert!(!saved.live_lease(), "a marker alone is not a lock");
}

#[test]
fn inactive_bypass_offline_blind_and_audition_reject_the_sidecar() {
    assert!(safe_mode(SignalState::Active, false, false, false));
    assert!(!safe_mode(SignalState::Inactive, false, false, false));
    assert!(!safe_mode(SignalState::Bypassed, false, false, false));
    assert!(!safe_mode(SignalState::Active, true, false, false));
    assert!(!safe_mode(SignalState::Active, false, true, false));
    assert!(!safe_mode(SignalState::Active, false, false, true));
}

#[test]
fn watch_budget_is_platform_scoped_and_never_catches_up() {
    let target_ms: u64 = if cfg!(target_os = "windows") { 12 } else { 16 };
    assert_eq!(TICK, Duration::from_millis(target_ms));
    for work in [0_u64, 9, 11, 12, 15, 16, 25, 110] {
        let elapsed = Duration::from_millis(work);
        assert_eq!(
            next_wait(true, elapsed),
            Some(Duration::from_millis(target_ms.saturating_sub(work).max(1)))
        );
        assert_eq!(next_wait(false, elapsed), None);
    }
}

#[test]
fn optional_batch_keeps_v1_fields_and_rejects_oversize() {
    let mut wire = Wire {
        v: 1,
        source_ns: 1,
        measured_ns: 1,
        owner: "a".repeat(36),
        seq: 7,
        sampled_at_ms: 80,
        channels: 2,
        ahead_seconds: 0.04,
        position: [Some(0.25), Some(0.5)],
        velocity: [Some(0.0), Some(0.1)],
        batch: Some(WireBatch {
            origin_before_snapshot_us: 700,
            age_at_projection_us: 8_000,
            points: vec![[16_670, 2500, 5000, 0, 10], [33_340, 2600, 5200, 1, 15]],
        }),
    };
    let sample: serde_json::Value =
        serde_json::from_slice(&encode_v1_with_optional_batch(&wire).unwrap()).unwrap();
    assert_eq!(sample["v"], 1);
    assert_eq!(sample["seq"], 7);
    assert_eq!(sample["position"][0], 0.25);
    assert_eq!(sample["batch"]["points"][1][0], 33_340);
    wire.batch.as_mut().unwrap().points = vec![[1234567; 5]; 128]; // defensive encoder control
    let bytes = encode_v1_with_optional_batch(&wire).unwrap();
    assert!(bytes.len() <= MAX_WIRE_BYTES);
    let legacy: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
    assert!(legacy.get("batch").is_none());
    assert_eq!(legacy["position"], sample["position"]);
    assert_eq!(legacy["sampled_at_ms"], sample["sampled_at_ms"]);
    assert!(sample.get("source_ns").is_none() && legacy.get("source_ns").is_none());
    // Kirin OS v1 reconstructs only these fields. Dropping optional data must
    // never change origin, sample identity, or any base value used by that reader.
    let mut base_fields = sample.as_object().unwrap().clone();
    assert!(base_fields.remove("batch").is_some());
    assert_eq!(base_fields.len(), 8);
    for key in [
        "v",
        "owner",
        "seq",
        "sampled_at_ms",
        "channels",
        "ahead_seconds",
        "position",
        "velocity",
    ] {
        assert!(
            base_fields.contains_key(key),
            "missing Kirin OS v1 field: {key}"
        );
    }
    assert_eq!(legacy.as_object().unwrap(), &base_fields);
    wire.batch = None;
    assert_eq!(
        serde_json::to_value(&wire).unwrap(),
        legacy,
        "native no-batch and overflow fallback must agree"
    );
}

// Controlled source and writer-ready clocks only. Nothing here reads OS, paints a pixel,
// sleeps, writes the sidecar, or starts the production worker.
static LATENCY_CLOCK: AtomicU64 = AtomicU64::new(BEGIN_NS);
extern "C" fn latency_test_clock() -> u64 {
    std::panic::catch_unwind(|| LATENCY_CLOCK.load(SeqCst)).unwrap_or(0)
}

fn writer_ready_budget(rate: u64, frames: u64, writer_ms: u64) -> (f64, f64, f64) {
    const BASE: u64 = 9_000_000_000;
    const WARM_MS: u64 = 400;
    const WINDOW_MS: u64 = 2_000;
    let lease = WatchSnapshotLease::new();
    let route = bound(
        lease.owner_id(),
        Path::new("only-in-memory"),
        Instant::now(),
    );
    let sample = LiveVu::default();
    sample.bind_clock(latency_test_clock);
    let wall = UNIX_EPOCH + Duration::from_secs(1_700_000_000);
    let timeline = |frame: u64| frame * 1_000_000_000 / rate;
    let subframes = rate.div_ceil(60);
    let block_ms = timeline(frames) as f64 / 1_000_000.0;
    let mut seen: Option<(PathBuf, u64, u64)> = None;
    let (mut seqs, mut available_points, mut worst_ns) = (0, 0, 0);
    let mut next_frame = 0;
    for ms in (0..WARM_MS + WINDOW_MS).step_by(writer_ms as usize) {
        let elapsed = ms * 1_000_000;
        while timeline(next_frame + frames) <= elapsed {
            let stamp = BASE + timeline(next_frame);
            // LiveTap emits ceil(rate/60)-frame slices strictly before terminal.
            // Values here are test inputs; the oscillator is covered by the native tests.
            let points: Vec<[i32; 5]> = (subframes..frames)
                .step_by(subframes as usize)
                .map(|f| [(timeline(f) / 1000) as i32, 2_000, 2_100, 0, 0])
                .collect();
            sample.publish_batch(
                stamp,
                2,
                [0.2, 0.21, 0.0, 0.0, frames as f64 / rate as f64],
                stamp,
                &points,
            );
            next_frame += frames;
        }
        LATENCY_CLOCK.store(BASE + elapsed, SeqCst);
        let Some(wire) = sample.read(&route, wall + Duration::from_millis(ms)) else {
            continue;
        };
        if same_written(seen.as_ref(), &route, wire.seq) {
            continue;
        }
        let bytes = encode_v1_with_optional_batch(&wire).expect("bounded writer bytes");
        let encoded: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
        assert_eq!(encoded["seq"].as_u64(), Some(wire.seq));
        assert!(encoded.get("source_ns").is_none());
        seen = Some((route.path.clone(), route.format, wire.seq));
        if ms < WARM_MS {
            continue;
        }
        seqs += 1;
        available_points += 1 + encoded["batch"]["points"].as_array().map_or(0, Vec::len);
        worst_ns = worst_ns.max(BASE + elapsed - wire.source_ns);
    }
    let worst_ms = worst_ns as f64 / 1_000_000.0;
    assert!(
        seqs > 0 && worst_ms <= block_ms + writer_ms as f64 + 1.0,
        "latest bytes must not duplicate or pretend older writes"
    );
    let scale = 1_000.0 / WINDOW_MS as f64;
    println!("VU_WRITER_READY rate={rate} frames={frames} writer_ms={writer_ms} worst_ms={worst_ms:.3} distinct_v1_hz={:.2} available_points_hz={:.2} reader_os_hz=UNMEASURED paint_hz=UNMEASURED",
             seqs as f64 * scale, available_points as f64 * scale);
    (
        worst_ms,
        seqs as f64 * scale,
        available_points as f64 * scale,
    )
}

#[test]
fn watch_vu_480_2048_writer_ready_metrics_keep_batch_distinct_from_v1() {
    // One worker exercise owns LATENCY_CLOCK to avoid parallel test interference.
    for writer in [12, 16] {
        let short = writer_ready_budget(48_000, 480, writer);
        let long = writer_ready_budget(48_000, 2048, writer);
        let slowest = writer_ready_budget(44_100, 2048, writer);
        assert!(slowest.0 <= 100.0 && slowest.1 < 30.0 && slowest.2 >= 30.0,
                "stated thresholds apply to modeled producer/transport contributions only, never host paint");
        let fast = writer_ready_budget(192_000, 32, writer);
        assert!(
            fast.0 <= 100.0 && fast.1 >= 30.0 && fast.1 == fast.2,
            "simulated writer coalesces fast callbacks rather than fabricating batch points"
        );
        assert!(short.0 <= 100.0 && short.1 >= 30.0 && short.1 == short.2);
        assert!(
            long.0 <= 100.0 && long.1 < 30.0 && long.2 >= 30.0,
            "2048 v1 cannot pass 30 Hz merely because extra wire points exist"
        );
    }
}

// Deterministic WRITE-READY observation, not a physical commit, reader ingest,
// presentation, or a claim that synthetic writer times are real scheduler data.
#[test]
fn onset_uses_first_distinct_moving_wire_and_real_batch_values_only() {
    static ONSET_CLOCK: AtomicU64 = AtomicU64::new(0);
    extern "C" fn onset_clock() -> u64 {
        std::panic::catch_unwind(|| ONSET_CLOCK.load(SeqCst)).unwrap_or(0)
    }
    let vu = LiveVu::default();
    vu.bind_clock(onset_clock);
    let lease = WatchSnapshotLease::new();
    let route = bound(
        lease.owner_id(),
        Path::new("only-in-memory"),
        Instant::now(),
    );
    let wall = UNIX_EPOCH + Duration::from_secs(1_700_000_000);
    let source = 20_000_000_000;
    vu.publish(source - 25_000_000, 2, [0.0, 0.0, 0.0, 0.0, 0.01]);
    ONSET_CLOCK.store(source - 20_000_000, SeqCst);
    let baseline = vu.read(&route, wall).expect("timed baseline");
    vu.publish_batch(
        source,
        2,
        [0.01, 0.02, 0.0, 0.0, 0.04],
        source,
        &[[16_667, 100, 200, 0, 0], [33_334, 100, 200, 0, 0]],
    );
    ONSET_CLOCK.store(source + 50_000_000, SeqCst);
    let ready = vu.read(&route, wall + Duration::from_millis(70)).unwrap();
    let bytes = encode_v1_with_optional_batch(&ready).unwrap();
    let parsed: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
    assert_eq!(ready.seq, baseline.seq + 1);
    assert_ne!(ready.position, baseline.position);
    assert_eq!((ONSET_CLOCK.load(SeqCst) - source) / 1_000_000, 50);
    assert_eq!(
        parsed["batch"]["points"][0][1],
        parsed["batch"]["points"][1][1]
    );
    assert_eq!(
        parsed["batch"]["points"][0][2],
        parsed["batch"]["points"][1][2]
    );
    let seen = (route.path.clone(), route.format, ready.seq);
    ONSET_CLOCK.store(source + 74_000_000, SeqCst);
    assert!(same_written(
        Some(&seen),
        &route,
        vu.read(&route, wall).unwrap().seq
    ));
    ONSET_CLOCK.store(source + 75_000_000, SeqCst);
    assert!(
        vu.read(&route, wall).is_none(),
        "expired ingress cannot be labelled as a late first motion"
    );
}

#[test]
fn vu_late_copy_cannot_label_old_ingress_as_fresh() {
    let sample = LiveVu::default();
    static LATE_COPY_CLOCK: AtomicU64 = AtomicU64::new(0);
    extern "C" fn late_copy_time() -> u64 {
        std::panic::catch_unwind(|| LATE_COPY_CLOCK.load(SeqCst)).unwrap_or(0)
    }
    sample.bind_clock(late_copy_time);
    let lease = WatchSnapshotLease::new();
    let route = bound(
        lease.owner_id(),
        Path::new("only-in-memory"),
        Instant::now(),
    );
    let source = 20_000_000_000;
    // Call-site passes ingress to both timestamps. A 77 ms write delay cannot
    // be recovered by a recent file timestamp or by repeating the sequence.
    sample.publish_batch(source, 2, [0.2, 0.2, 0.0, 0.0, 0.01], source, &[]);
    LATE_COPY_CLOCK.store(source + 77_000_000, SeqCst);
    assert!(sample
        .read(&route, UNIX_EPOCH + Duration::from_secs(1_700_000_000))
        .is_none());
}

#[test]
fn writer_overlap_gets_one_bounded_read_without_retaining_ineligible_data() {
    use std::cell::Cell;
    // Starting sequence, sequence after first read, allowed second read.
    for (before, after, eligible, expected_reads, expected) in [
        (2, 4, true, 2, Some(4)),
        (3, 4, true, 2, Some(4)),
        (2, 4, false, 2, None),
        (2, 2, true, 1, None),
        (2, 3, true, 1, None),
        (3, 3, true, 1, None),
    ] {
        let version = Cell::new(before);
        let count = Cell::new(0);
        let result = read_at_most_twice_after_writer_overlap(
            || version.get(),
            || {
                count.set(count.get() + 1);
                if count.get() == 1 {
                    version.set(after);
                    return None;
                }
                eligible.then_some(after)
            },
        );
        assert_eq!(count.get(), expected_reads, "before={before} after={after}");
        assert_eq!(result, expected);
    }
}

#[test]
fn eight_owners_keep_only_each_own_fresh_write_after_overlap() {
    for count in [1, 2, 4, 8] {
        let dir = tempfile::tempdir().unwrap();
        let leases: Vec<_> = (0..count)
            .map(|_| {
                let mut lease = WatchSnapshotLease::new();
                lease.bind(dir.path()).unwrap();
                lease
            })
            .collect();
        let routes: Vec<_> = leases
            .iter()
            .map(|lease| bound(lease.owner_id(), dir.path(), Instant::now()))
            .collect();
        let written: Vec<_> = routes
            .iter()
            .enumerate()
            .map(|(index, r)| {
                let payload = [index as u8];
                crate::atomic_file::write_bytes_atomic_if(&r.path, &payload, || r.live_lease())
                    .unwrap();
                (r.path.clone(), r.format, 5)
            })
            .collect();
        let vu = LiveVu::default();
        // Its own clock and route times: other tests move TEST_CLOCK, and load delays setup.
        extern "C" fn young() -> u64 {
            std::panic::catch_unwind(|| BEGIN_NS).unwrap_or(0)
        }
        vu.bind_clock(young);
        for _ in 0..6 {
            vu.publish(BEGIN_NS, 2, [0.2, 0.4, 0.9, 0.1, 0.01]);
        }
        // An overlap: the tap moved on while this lap was reading.
        let lap = |route| hold::Lap {
            vu: &vu,
            binding: Some(route),
            format_scope: 1,
            before: vu.seq.load(SeqCst) - 2,
            now: route.checked,
            source_ns: BEGIN_NS,
            channels: 2,
        };
        let other = dir.path().join("other.json");
        for (i, route) in routes.iter().enumerate() {
            // A file that is not this binding's leaves, and no owner's file with it.
            std::fs::write(&other, [9]).unwrap();
            let mut foreign = Some((other.clone(), route.format, 5));
            let settled = lap(route).settle(&mut foreign, None, || true, Route::live_lease);
            assert_eq!(settled, hold::Settled::Removed(hold::Gone::Rebound));
            assert!(!other.exists() && routes.iter().all(|r| r.path.exists()));
            let mut own = Some(written[i].clone());
            let settled = lap(route).settle(&mut own, None, || true, Route::live_lease);
            assert!(settled.keep() && own.is_some());
            // A retention decision never rewrites or renames the old bytes.
            assert_eq!(std::fs::read(&route.path).unwrap(), vec![i as u8]);
        }
    }
}

include!("fast_vu_detached_owner_tests.rs");

#[path = "fast_vu_cadence_tests.rs"]
mod cadence;
