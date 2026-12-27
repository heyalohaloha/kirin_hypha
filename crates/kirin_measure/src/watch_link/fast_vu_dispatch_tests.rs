use super::*;
use crate::{watch_snapshot_lease::WatchSnapshotLease, SignalState};
use serde_json::Value;
use std::time::UNIX_EPOCH;

const MS: u64 = 1_000_000;
const BASE: u64 = 3_000 * MS;
thread_local! { static CLOCK: std::cell::Cell<u64> = const { std::cell::Cell::new(BASE) }; }
extern "C" fn now() -> u64 {
    std::panic::catch_unwind(|| CLOCK.with(|c| c.get())).unwrap_or(0)
}

fn fixture() -> (tempfile::TempDir, WatchSnapshotLease, Route) {
    let dir = tempfile::tempdir().unwrap();
    let mut lease = WatchSnapshotLease::new();
    lease.bind(dir.path()).unwrap();
    let r = tests::bound(lease.owner_id(), dir.path(), Instant::now());
    (dir, lease, r)
}

#[test]
fn dispatch_matrix_commits_real_batches_and_keeps_original_clocks() {
    let (_dir, _lease, route) = fixture();
    let wall = UNIX_EPOCH + Duration::from_secs(1_800_000_000);
    for rate in [44100_u64, 48000, 96000] {
        for frames in [64_u64, 128, 256, 512, 1024, 2048, 4096] {
            let span = frames * 1_000_000_000 / rate;
            let ahead = span as f64 * 1e-9;
            let step = rate.div_ceil(60);
            let points: Vec<_> = (step..frames)
                .step_by(step as usize)
                .map(|f| [(f * MS / rate) as i32, 1200, 1300, 0, 0])
                .collect();
            for (quantum, quiet) in [(1, 16 * MS), (15_625_000, 12 * MS)] {
                let round = |ns: u64| ns.div_ceil(quantum) * quantum;
                let cost = MS.min(span / 4);
                let slot = LiveVu::default();
                slot.bind_realtime_clock(now);
                CLOCK.with(|c| c.set(BASE));
                let mut previous_end = BASE;
                let next_origin = std::cell::Cell::new(BASE);
                let advance = |until| {
                    assert!(now() <= until);
                    while next_origin.get() + cost <= until {
                        let next = next_origin.get();
                        CLOCK.with(|c| c.set(next + cost));
                        slot.publish_batch(next, 2, [0.1, 0.2, 0.0, 0.0, ahead], next, &points);
                        next_origin.set(next + span);
                    }
                    CLOCK.with(|c| c.set(until));
                };
                let mut probe = BASE + round(quiet);
                for _ in 0..6 {
                    // Run the producer up to the next scheduled read. Short
                    // callbacks overwrite the slot while the worker sleeps.
                    advance(probe);
                    let next = next_origin.get();
                    let origin = next - span;
                    let k = (origin - BASE) / span;
                    let wire = slot
                        .read(&route, wall + Duration::from_nanos(now() - BASE))
                        .unwrap();
                    assert_eq!(wire.measured_ns, origin + cost);
                    let active = slot.receipt(&route, SignalState::Active, wall).unwrap();
                    assert_eq!(active.seq, wire.seq);
                    assert_eq!(active.state, "active");
                    let bytes = encode_v1_with_optional_batch(&wire).unwrap();
                    let mut times = FileTimes::default();
                    times
                        .commit(
                            &route.path,
                            &bytes,
                            || route.live_lease() && slot.sample_age(origin).is_some(),
                            || {
                                advance(now() + MS);
                                now()
                            },
                        )
                        .unwrap();
                    assert_eq!(times.flushed.get() + MS, times.published);
                    assert!(times.published - origin <= 118 * MS);
                    assert!(times.published - previous_end <= 90 * MS);
                    // The POST owner is woken at the probe, in parallel with
                    // this write. Allow the same two ms for its own write.
                    assert!(probe + 2 * MS - previous_end <= 32 * MS);
                    let read: Value =
                        serde_json::from_slice(&std::fs::read(&route.path).unwrap()).unwrap();
                    assert_eq!(read["v"], 1);
                    assert_eq!(read["seq"], k + 1);
                    assert_eq!(read["sampled_at_ms"], 1_800_000_000_000 + k * span / MS);
                    assert_eq!(
                        read["batch"]["points"].as_array().map_or(0, Vec::len),
                        points.len()
                    );
                    assert!(read.get("measured_ns").is_none());
                    assert!(read.get("source_ns").is_none());
                    previous_end = origin + span;
                    let mut elapsed = Duration::from_millis(2);
                    // A coarse timer never rests; a block with interior points never waits.
                    let mut rest = quantum == 1 && points.is_empty();
                    probe += 2 * MS;
                    loop {
                        let live = probe - origin < MAX_SAMPLE.as_nanos() as u64;
                        let interval = if live {
                            dispatch_wait(true, true, rest, ahead, elapsed)
                                .unwrap()
                                .as_nanos() as u64
                        } else {
                            quiet
                        };
                        probe += round(interval);
                        elapsed = Duration::ZERO;
                        rest = false;
                        if probe >= next + cost {
                            break;
                        }
                    }
                }
            }
        }
    }
    assert_eq!(
        dispatch_wait(false, true, true, 0.047, Duration::ZERO),
        None
    );
    assert_eq!(
        dispatch_wait(true, true, false, 0.047, Duration::ZERO),
        Some(Duration::from_millis(4))
    );
    assert_eq!(
        dispatch_wait(true, true, false, 0.047, Duration::from_millis(30)),
        Some(Duration::from_millis(1))
    );
    for rest in [false, true] {
        assert_eq!(
            dispatch_wait(true, false, rest, 0.047, Duration::ZERO),
            Some(TICK)
        );
        assert_eq!(dispatch_wait(false, true, rest, 0.01, Duration::ZERO), None);
    }
}

/// Files a second and the longest gap for one short block length, with the worker's
/// own wait rule. `timer` is the step a wait is rounded up to; each write takes 3 ms.
/// `burst` is what the host already rendered beyond the block itself.
fn short_block_files(span: u64, burst: u64, timer: u64) -> (usize, u64) {
    let (mut at, mut last, mut late) = (0_u64, None, false);
    let mut files = Vec::new();
    while at < 10_000 * MS {
        let newest = at / span;
        let wrote = last != Some(newest);
        let elapsed = if wrote { 3 * MS } else { MS / 10 };
        if wrote {
            last = Some(newest);
            files.push(at);
        }
        let ahead = (span + burst) as f64 * 1e-9;
        let spent = Duration::from_nanos(elapsed);
        let wait = dispatch_wait(true, true, wrote && !late, ahead, spent).unwrap();
        let took = (wait.as_nanos() as u64).div_ceil(timer) * timer;
        late = woke_late(wait, Duration::from_nanos(took));
        at += elapsed + took;
    }
    let gap = files.windows(2).map(|w| w[1] - w[0]).max().unwrap();
    (files.len() / 10, gap / MS)
}

#[test]
fn a_short_block_needle_writes_half_the_files_and_stays_above_thirty_a_second() {
    for frames in [64_u64, 128, 256, 480, 512] {
        let span = frames * 1_000_000_000 / 48_000;
        // REAPER on a shared Windows device reported 10 to 21 ms ahead at 512 samples.
        for burst in [0, 4 * MS, 10 * MS] {
            let (files, gap) = short_block_files(span, burst, MS / 2);
            assert!((45..=50).contains(&files), "{frames}: {files} a second");
            assert!(gap <= 22, "{frames}: {gap} ms");
            // Windows can leave a hidden DAW on its 15.6 ms timer.
            let (files, gap) = short_block_files(span, burst, 15_625_000);
            assert!(files >= 45, "{frames} coarse: {files} a second");
            assert!(gap <= 36, "{frames} coarse: {gap} ms");
        }
    }
}

#[test]
fn post_stop_resume_and_retirement_do_not_relabel_a_measurement() {
    let (dir, lease, mut r) = fixture();
    let path = dir.path().join("post.json");
    let meta = WatchMetadata::default();
    meta.bind_live_vu_realtime_clock(now);
    let side = Sidecar::default();
    r.format = meta.format_scope.load(SeqCst);
    *side.shared.route.lock().unwrap() = Some(r.clone());
    meta.fast_vu.wanted.store(side.shared.token, SeqCst);
    let read = |state| {
        let mut wire = r#"{"v":2,"role":"POST","meter_display":{"sampled_at_ms":null}}"#.to_owned();
        let legacy: Value = serde_json::from_str(&wire).unwrap();
        let receipt = side.attach_post(&meta, &path, lease.owner_id(), state, &mut wire)?;
        side.write_post(&meta, &path, wire.as_bytes(), receipt)
            .unwrap();
        let mut body: Value = serde_json::from_slice(&std::fs::read(&path).unwrap()).unwrap();
        assert_eq!(body["v"], 2);
        assert_eq!(body["vu_observation"]["v"], 3);
        assert!(body["meter_display"]["sampled_at_ms"].is_null());
        let receipt = body
            .as_object_mut()
            .unwrap()
            .remove("vu_observation")
            .unwrap();
        assert_eq!(body, legacy);
        Some(receipt)
    };
    use SignalState::{Active, Bypassed, Inactive};
    CLOCK.with(|c| c.set(BASE + MS));
    meta.publish_live_vu(BASE, 1, [0.1, 0., 0., 0., 0.01]);
    assert_eq!(read(Active).unwrap()["seq"], 1);
    for (target, owner) in [
        (path.clone(), "wrong-owner"),
        (dir.path().join("pre.json"), lease.owner_id()),
    ] {
        let mut legacy = "{}".to_owned();
        assert!(side
            .attach_post(&meta, &target, owner, Active, &mut legacy)
            .is_none());
        assert_eq!(legacy, "{}");
    }
    let original = format!(
        "{{\"pad\":\"{}\"}}",
        "x".repeat(super::super::MAX_WATCH_BYTES - 10)
    );
    let mut full = original.clone();
    assert!(side
        .attach_post(&meta, &path, lease.owner_id(), Active, &mut full)
        .is_none());
    assert_eq!(full, original);
    assert_eq!(read(Inactive), None);
    assert_eq!(read(Bypassed), None);
    meta.publish_live_vu(BASE, 0, [0.; 5]);
    assert_eq!(read(Inactive), None);
    CLOCK.with(|c| c.set(BASE + 11 * MS));
    meta.publish_live_vu(0, 0, [0.; 5]);
    assert_eq!(read(Inactive), None);
    meta.publish_live_vu_stop(BASE + 10 * MS);
    let stop = read(Inactive).unwrap();
    assert_eq!(stop["state"], "inactive");
    assert!(stop["measured_at_ms"].as_u64().unwrap() > 0);
    assert_eq!(
        stop["callback_at_ms"].as_u64().unwrap() + 1,
        stop["measured_at_ms"]
    );
    assert_eq!(read(Active), None);
    CLOCK.with(|c| c.set(BASE + 86 * MS));
    assert_eq!(read(Inactive), None);
    meta.publish_live_vu(now(), 2, [0.1, 0.2, 0., 0., 0.01]);
    assert_eq!(read(Active).unwrap()["seq"], 5);
    side.shared
        .route
        .lock()
        .unwrap()
        .as_mut()
        .unwrap()
        .after_seq = 10;
    assert_eq!(read(Active), None);
    meta.publish_live_vu(now(), 1, [0.; 5]);
    meta.retire_format_observations();
    assert_eq!(read(Active), None);
}

#[test]
fn legacy_clock_is_never_called_from_audio_even_on_a_second_registration() {
    static CALLS: AtomicU64 = AtomicU64::new(0);
    extern "C" fn worker_only() -> u64 {
        std::panic::catch_unwind(|| {
            CALLS.fetch_add(1, SeqCst);
            BASE
        })
        .unwrap_or(0)
    }
    let slot = LiveVu::default();
    slot.bind_clock(worker_only);
    slot.bind_realtime_clock(worker_only);
    slot.publish(BASE, 1, [0.; 5]);
    assert_eq!(CALLS.load(SeqCst), 0);
    assert_eq!(slot.measured_ns.load(SeqCst), 0);
    assert_eq!(slot.sample_age(BASE), Some(Duration::ZERO));
    assert_eq!(CALLS.load(SeqCst), 1);
}

#[test]
fn inactive_requires_a_complete_new_retirement_and_active_requires_valid_input() {
    let (_dir, _lease, route) = fixture();
    let slot = LiveVu::default();
    slot.bind_realtime_clock(now);
    assert!(!slot.closed_after(0));
    slot.publish(0, 0, [0.; 5]);
    assert!(!slot.closed_after(0));
    slot.stop(now());
    assert!(slot.closed_after(0));
    assert!(!slot.closed_after(4));
    slot.seq.store(5, SeqCst);
    assert!(!slot.closed_after(0));
    slot.seq.store(6, SeqCst);
    for bad in [f64::NAN, f64::INFINITY, -1.0, 65.0] {
        slot.publish(now(), 1, [bad, 0., 0., 0., 0.01]);
        assert!(slot
            .receipt(&route, SignalState::Active, SystemTime::now())
            .is_none());
    }
}

#[test]
fn failed_rename_cannot_emit_a_success_receipt() {
    let (_dir, _lease, route) = fixture();
    let mut times = FileTimes::default();
    assert_eq!(
        times.commit(&route.path, b"{}", || false, || now()),
        Err("commit_eligibility_changed")
    );
    assert!(!route.path.exists());
    assert_eq!(times.unix_ms, 0);
}

#[test]
fn failing_first_needle_ring_doubles_to_one_second() {
    let start = Instant::now();
    let mut ring = FirstNeedleRing::default();
    // A lap every 4 ms for 5 s while the write never succeeds.
    let rung: Vec<u64> = (0..=1_250)
        .map(|lap| lap * 4)
        .filter(|ms| ring.due(start + Duration::from_millis(*ms)))
        .collect();
    assert_eq!(rung, [0, 100, 300, 700, 1500, 2500, 3500, 4500]);
    // A written needle starts over.
    ring = FirstNeedleRing::default();
    assert!(ring.due(start + Duration::from_millis(5_001)));
}
