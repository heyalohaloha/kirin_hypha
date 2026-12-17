use super::*;
use crate::{watch_snapshot_lease::WatchSnapshotLease, SignalState};
use std::time::UNIX_EPOCH;

const BEGIN_NS: u64 = 1_000_000_000;
static TEST_CLOCK: AtomicU64 = AtomicU64::new(BEGIN_NS);
extern "C" fn test_clock() -> u64 {
    std::panic::catch_unwind(|| TEST_CLOCK.load(SeqCst)).unwrap_or(0)
}

fn bound(owner: &str, dir: &Path, checked: Instant) -> Route {
    let lease_marker = crate::watch_snapshot_lease::owner_marker_path(dir, owner).unwrap();
    Route {
        path: lease_marker.with_extension("vu.json"),
        lease_marker,
        owner: uuid::Uuid::parse_str(owner).unwrap(),
        format: 1,
        after_seq: 0,
        checked,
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
fn the_25ms_budget_counts_work_and_does_not_send_catch_up_ticks() {
    for (work, live_wait, idle_wait) in [
        (0, 25, 100),
        (9, 16, 91),
        (24, 1, 76),
        (25, 1, 75),
        (110, 1, 1),
    ] {
        assert_eq!(
            next_wait(true, Duration::from_millis(work)),
            Duration::from_millis(live_wait)
        );
        assert_eq!(
            next_wait(false, Duration::from_millis(work)),
            Duration::from_millis(idle_wait)
        );
    }
}
