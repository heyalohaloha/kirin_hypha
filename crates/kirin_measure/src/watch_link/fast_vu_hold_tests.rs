use super::super::{safe_mode, Wire};
use super::*;
use crate::{watch_snapshot_lease::WatchSnapshotLease, SignalState};
use std::{cell::Cell, time::UNIX_EPOCH};

const BEGIN_NS: u64 = 1_000_000_000;
const MS: u64 = 1_000_000;

thread_local! {
    static CLOCK: Cell<u64> = const { Cell::new(BEGIN_NS) };
}
extern "C" fn clock() -> u64 {
    std::panic::catch_unwind(|| CLOCK.try_with(Cell::get).unwrap_or(0)).unwrap_or(0)
}
fn at(ms: u64) {
    CLOCK.set(BEGIN_NS + ms * MS);
}
const LEVELS: [f64; 5] = [0.2, 0.4, 0.9, 0.1, 0.01];

/// One owner with its own v1 file written from a sample taken at 0 ms.
struct Shown {
    _dir: tempfile::TempDir,
    lease: Option<WatchSnapshotLease>,
    vu: LiveVu,
    route: Route,
    written: Option<(PathBuf, u64, u64)>,
    bytes: Vec<u8>,
    modified: std::time::SystemTime,
    now: Instant,
}

fn route(owner: &str, dir: &Path, checked: Instant) -> Route {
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

impl Shown {
    fn new() -> Self {
        at(0);
        let dir = tempfile::tempdir().unwrap();
        let mut lease = WatchSnapshotLease::new();
        lease.bind(dir.path()).unwrap();
        let vu = LiveVu::default();
        vu.bind_clock(clock);
        vu.publish(BEGIN_NS, 2, LEVELS);
        let now = Instant::now();
        let route = route(lease.owner_id(), dir.path(), now);
        let wire: Wire = vu
            .read(&route, UNIX_EPOCH + Duration::from_secs(1))
            .unwrap();
        let bytes = serde_json::to_vec(&wire).unwrap();
        std::fs::write(&route.path, &bytes).unwrap();
        let modified = std::fs::metadata(&route.path).unwrap().modified().unwrap();
        let written = Some((route.path.clone(), route.format, wire.seq));
        Self {
            _dir: dir,
            lease: Some(lease),
            vu,
            route,
            written,
            bytes,
            modified,
            now,
        }
    }

    fn lap(&self) -> Lap<'_> {
        Lap {
            vu: &self.vu,
            binding: Some(&self.route),
            format_scope: 1,
            before: self.vu.seq.load(SeqCst),
            now: self.now,
            source_ns: BEGIN_NS,
            channels: 2,
        }
    }

    /// One lap without a new value.
    fn settle(&mut self) -> Settled {
        let mut written = self.written.take();
        let settled = self
            .lap()
            .settle(&mut written, None, || true, Route::live_lease);
        self.written = written;
        settled
    }

    fn untouched(&self) {
        assert_eq!(std::fs::read(&self.route.path).unwrap(), self.bytes);
        assert_eq!(
            std::fs::metadata(&self.route.path)
                .unwrap()
                .modified()
                .unwrap(),
            self.modified
        );
    }
}

fn held(age_ms: u64) -> Settled {
    Settled::Held {
        age: Duration::from_millis(age_ms),
        overlapped: false,
    }
}

#[test]
fn a_late_sample_keeps_the_file_untouched_until_it_is_300_ms_old() {
    let mut shown = Shown::new();
    for ms in [76, 150, 299] {
        at(ms);
        let settled = shown.settle();
        assert_eq!(settled, held(ms));
        assert!(!settled.keep(), "a kept file is not a new sample");
        shown.untouched();
    }
    at(300);
    assert_eq!(shown.settle(), Settled::Removed(Gone::Expired));
    assert!(shown.written.is_none() && !shown.route.path.exists());
    assert_eq!(shown.settle(), Settled::Nothing);
}

#[test]
fn a_route_not_looked_at_for_250_ms_is_late_not_closed() {
    let mut shown = Shown::new();
    at(20);
    shown.now += Duration::from_millis(250);
    let settled = shown.settle();
    assert_eq!(settled, held(20));
    assert!(!settled.keep());
    shown.untouched();
}

#[test]
fn a_fresh_sample_that_cannot_be_read_for_no_late_reason_removes_the_file() {
    let mut shown = Shown::new();
    at(20);
    assert_eq!(shown.settle(), Settled::Removed(Gone::Unreadable));
    assert!(!shown.route.path.exists());
}

#[test]
fn an_audio_writer_overlap_stays_live_only_while_the_sample_is_young() {
    for (ms, live) in [(24, true), (74, true), (75, false), (299, false)] {
        let mut shown = Shown::new();
        at(ms);
        let mut written = shown.written.take();
        let mut lap = shown.lap();
        lap.before += 1;
        let settled = lap.settle(&mut written, None, || true, Route::live_lease);
        assert_eq!(
            settled,
            Settled::Held {
                age: Duration::from_millis(ms),
                overlapped: live
            }
        );
        assert_eq!(settled.keep(), live);
        shown.untouched();
    }
}

#[test]
fn every_closing_reason_removes_a_held_file_in_the_next_lap() {
    type Change = fn(&mut Shown);
    let closing: [(Change, Gone); 6] = [
        (|s| s.route.after_seq = 100, Gone::Rebound),
        (|s| s.route.path.push("other"), Gone::Rebound),
        (|s| s.route.format = 2, Gone::FormatOrChannels),
        (
            |s| s.vu.publish(BEGIN_NS + 10 * MS, 1, LEVELS),
            Gone::FormatOrChannels,
        ),
        (|s| s.vu.stop(BEGIN_NS + 10 * MS), Gone::FormatOrChannels),
        (|s| drop(s.lease.take()), Gone::Lease),
    ];
    for (change, why) in closing {
        let mut shown = Shown::new();
        let file = shown.route.path.clone();
        at(100);
        assert_eq!(shown.settle(), held(100));
        change(&mut shown);
        assert_eq!(shown.settle(), Settled::Removed(why), "{why:?}");
        assert!(!file.exists(), "{why:?}");
    }
}

#[test]
fn stop_offline_blind_audition_and_a_lost_binding_remove_a_held_file_at_once() {
    let gates = [
        (SignalState::Inactive, false, false, false),
        (SignalState::Bypassed, false, false, false),
        (SignalState::Active, true, false, false),
        (SignalState::Active, false, true, false),
        (SignalState::Active, false, false, true),
    ];
    for (signal, offline, blind, audition) in gates {
        let mut shown = Shown::new();
        at(100);
        assert_eq!(shown.settle(), held(100));
        let mut written = shown.written.take();
        let settled = shown.lap().settle(
            &mut written,
            None,
            || safe_mode(signal, offline, blind, audition),
            Route::live_lease,
        );
        assert_eq!(settled, Settled::Removed(Gone::Forbidden));
        assert!(written.is_none() && !shown.route.path.exists());
    }
    let mut shown = Shown::new();
    at(100);
    let mut written = shown.written.take();
    let mut lap = shown.lap();
    lap.binding = None;
    assert_eq!(
        lap.settle(&mut written, None, || true, Route::live_lease),
        Settled::Removed(Gone::NoBinding)
    );
    let mut shown = Shown::new();
    at(100);
    let mut written = shown.written.take();
    let mut lap = shown.lap();
    lap.source_ns = 0;
    assert_eq!(
        lap.settle(&mut written, None, || true, Route::live_lease),
        Settled::Removed(Gone::NoClock)
    );
}

#[test]
fn a_new_sample_after_a_hold_writes_the_same_path_and_another_path_removes_the_old_file() {
    let mut shown = Shown::new();
    at(200);
    assert_eq!(shown.settle(), held(200));
    at(210);
    shown.vu.publish(BEGIN_NS + 210 * MS, 2, LEVELS);
    let wire = shown
        .vu
        .read(&shown.route, UNIX_EPOCH + Duration::from_secs(2))
        .unwrap();
    let mut written = shown.written.take();
    let path = shown.route.path.clone();
    let settled = shown
        .lap()
        .settle(&mut written, Some(&path), || true, Route::live_lease);
    assert_eq!(settled, Settled::Current);
    assert!(written.is_some() && path.exists());
    assert!(wire.seq > written.as_ref().unwrap().2);
    let other = path.with_extension("other");
    let settled = shown
        .lap()
        .settle(&mut written, Some(&other), || true, Route::live_lease);
    assert_eq!(settled, Settled::Removed(Gone::Rebound));
    assert!(!path.exists());
}

#[test]
fn the_trace_counts_held_laps_and_how_each_hold_ended() {
    let mut hold = Hold::default();
    assert_eq!(hold.note(Settled::Current), None);
    for ms in [80, 140] {
        assert_eq!(hold.note(held(ms)), None);
    }
    assert_eq!(
        hold.note(Settled::Current),
        Some(("resumed", 2, Duration::from_millis(140)))
    );
    assert_eq!(
        hold.note(Settled::Removed(Gone::Forbidden)),
        Some(("forbidden", 0, Duration::ZERO))
    );
    assert_eq!(hold.note(held(90)), None);
    assert_eq!(hold.close(), ("worker_end", 1, Duration::from_millis(90)));
}
