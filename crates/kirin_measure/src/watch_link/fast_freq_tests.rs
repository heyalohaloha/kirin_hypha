use super::*;
use crate::channel_layout::ChannelLayout;
use crate::watch_snapshot_lease::{owner_marker_path, WatchSnapshotLease};
use serde_json::Value;
use std::cell::Cell;
use std::sync::Arc;

struct Bench {
    _dir: tempfile::TempDir,
    lease: WatchSnapshotLease,
    marker: PathBuf,
    runtime: Arc<SpectrumRuntime>,
    source: Source,
    writer: Writer,
    allowed: Cell<bool>,
    owned: Cell<bool>,
}

const WALL_MS: u64 = 1_700_000_000_000;

impl Bench {
    fn new() -> Self {
        let dir = tempfile::tempdir().unwrap();
        let mut lease = WatchSnapshotLease::new();
        lease.bind(dir.path()).unwrap();
        let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
        Self {
            marker: owner_marker_path(dir.path(), lease.owner_id()).unwrap(),
            _dir: dir,
            lease,
            source: Arc::downgrade(&runtime),
            runtime,
            writer: Writer::default(),
            allowed: Cell::new(true),
            owned: Cell::new(true),
        }
    }

    fn sync(&mut self, now: Instant) {
        self.writer.sync(
            Some(Target {
                marker: &self.marker,
                owner: uuid::Uuid::parse_str(self.lease.owner_id()).unwrap(),
                source: &self.source,
            }),
            now,
            SystemTime::UNIX_EPOCH + Duration::from_millis(WALL_MS),
            || self.allowed.get(),
            || self.owned.get(),
        );
    }

    fn read(&self) -> Option<Value> {
        let bytes = std::fs::read(self.marker.with_extension("freq.json")).ok()?;
        assert!(bytes.len() <= MAX_WIRE_BYTES);
        Some(serde_json::from_slice(&bytes).unwrap())
    }

    fn seq(&self) -> Option<u64> {
        self.read().map(|v| v["seq"].as_u64().unwrap())
    }
}

#[test]
fn every_computed_frame_is_written_once_with_the_mix_display_shape() {
    let mut b = Bench::new();
    let t0 = Instant::now();
    b.sync(t0);
    assert_eq!(b.read(), None, "nothing computed yet");
    // 30 frames in a second, looked at every 12 ms: one file per frame, no repeats.
    for frame in 0..30u64 {
        let at = t0 + Duration::from_millis(frame * 1000 / 30);
        let end = 48_000 + i64::try_from(frame).unwrap() * 1_600;
        let level = -70.0 + frame as f32 * 0.5;
        b.runtime.seed_watch_spectrum_frame_for_test(at, end, level);
        for look in [2, 14, 26] {
            b.sync(at + Duration::from_millis(look));
            let wire = b.read().unwrap();
            assert_eq!(wire["seq"], frame + 1);
            assert_eq!(wire["sampled_at_ms"], WALL_MS - 2, "the frame's own time");
        }
        let frames = b.runtime.try_watch_spectrum(at, true).unwrap().2.unwrap();
        let wire = b.read().unwrap();
        assert_eq!(wire["v"], 1);
        assert_eq!(wire["owner"], b.lease.owner_id());
        assert_eq!(wire.as_object().unwrap().len(), 5);
        assert_eq!(
            wire["spectrum"],
            serde_json::from_str::<Value>(
                &serde_json::to_string(&Spectrum::from_frames(&frames).unwrap()).unwrap()
            )
            .unwrap(),
            "one encoding for the slow and the fast copy"
        );
    }
}

#[test]
fn a_mid_side_frame_with_wide_numbers_stays_inside_the_reader_limit() {
    let mut b = Bench::new();
    assert!(b.runtime.set_mid_side_enabled(true));
    let now = Instant::now();
    b.runtime.seed_watch_spectrum_for_test(now);
    b.writer.seq = 9_007_199_254_740_990;
    b.sync(now);
    let wire = b.read().unwrap();
    assert_eq!(wire["spectrum"]["mode"], "mid_side");
    assert_eq!(
        wire["spectrum"]["bands_side"].as_str().unwrap().len(),
        wire["spectrum"]["bands"].as_str().unwrap().len()
    );
}

#[test]
fn a_busy_analysis_worker_keeps_the_frame_only_while_it_is_current() {
    let mut b = Bench::new();
    let t0 = Instant::now();
    b.runtime.seed_watch_spectrum_for_test(t0);
    b.sync(t0);
    assert_eq!(b.seq(), Some(1));
    let runtime = Arc::clone(&b.runtime);
    runtime.while_watch_spectrum_busy_for_test(|| {
        b.sync(t0 + Duration::from_millis(200));
        assert_eq!(b.seq(), Some(1), "a missed read is not a closed view");
        b.sync(t0 + Duration::from_millis(250));
        assert_eq!(b.seq(), None, "an old curve is never shown as a live one");
    });
    let t1 = t0 + Duration::from_millis(300);
    b.runtime.seed_watch_spectrum_for_test(t1);
    b.sync(t1);
    assert_eq!(b.seq(), Some(2), "numbers only grow");
}

#[test]
fn closing_switching_or_losing_the_right_to_publish_removes_the_file() {
    let shown = |b: &mut Bench, now| {
        b.allowed.set(true);
        b.owned.set(true);
        b.runtime.seed_watch_spectrum_for_test(now);
        b.sync(now);
        assert!(b.read().is_some());
    };
    let mut b = Bench::new();
    let now = Instant::now();

    shown(&mut b, now);
    b.allowed.set(false); // BLIND, LISTEN, stop, silence, offline, another pair or format
    b.sync(now);
    assert_eq!(b.read(), None);

    shown(&mut b, now);
    b.owned.set(false);
    b.runtime
        .seed_watch_spectrum_frame_for_test(now, 48_001, -60.0);
    b.sync(now);
    assert_eq!(b.read(), None, "a lost lease ends the frame before it");

    shown(&mut b, now);
    b.writer
        .sync(None, now, SystemTime::now(), || true, || true);
    assert_eq!(b.read(), None, "no FREQ facts for this row");

    shown(&mut b, now);
    assert!(b.runtime.set_enabled(false));
    b.sync(now);
    assert_eq!(b.read(), None, "the FREQ page was left");

    shown(&mut b, now);
    b.writer = Writer::default();
    assert_eq!(b.read(), None, "the worker ended");

    shown(&mut b, now);
    b.runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    b.sync(now);
    assert_eq!(b.read(), None, "the analysis engine is gone");
}
