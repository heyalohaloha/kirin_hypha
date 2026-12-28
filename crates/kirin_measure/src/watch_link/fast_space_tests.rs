use super::*;
use crate::channel_layout::ChannelLayout;
use crate::meter_session::MeterSession;
use crate::watch_snapshot_lease::{owner_marker_path, WatchSnapshotLease};
use serde_json::Value;
use std::cell::Cell;
use std::f64::consts::TAU;
use std::sync::Arc;

struct Bench {
    _dir: tempfile::TempDir,
    lease: WatchSnapshotLease,
    marker: PathBuf,
    meter: Arc<MeterSessionPublication>,
    source: Source,
    writer: Writer,
    allowed: Cell<bool>,
    owned: Cell<bool>,
    /// Wall and monotonic time move together from here.
    start: (Instant, SystemTime),
}

fn publication() -> Arc<MeterSessionPublication> {
    let meter = MeterSession::new(48_000, ChannelLayout::stereo()).unwrap();
    Arc::new(MeterSessionPublication::new(meter.snapshot()))
}

/// 80 ms of frames made by `signal(frame index) -> [left, right]`.
fn block(signal: impl Fn(usize) -> [f64; 2]) -> Vec<f64> {
    (0..3_840).flat_map(signal).collect()
}

fn tone(i: usize, hz: f64) -> f64 {
    (TAU * hz * i as f64 / 48_000.0).sin()
}

fn music(i: usize) -> [f64; 2] {
    [
        0.5 * tone(i, 440.0) + 0.2 * tone(i, 1_731.0),
        0.3 * tone(i, 440.0) - 0.25 * tone(i, 977.0),
    ]
}

fn unbase64(text: &str) -> Vec<u8> {
    const KEYS: &str = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut bits = 0_u32;
    let mut have = 0;
    let mut out = Vec::new();
    for c in text.chars().filter(|c| *c != '=') {
        bits = (bits << 6) | KEYS.find(c).unwrap() as u32;
        have += 6;
        if have >= 8 {
            have -= 8;
            out.push((bits >> have) as u8);
        }
    }
    out
}

/// What a reader restores: `(x, y)` in full-scale units.
fn restored(wire: &Value) -> Vec<[f64; 2]> {
    let full = wire["space"]["full"].as_f64().unwrap();
    unbase64(wire["space"]["points"].as_str().unwrap())
        .chunks(2)
        .map(|p| {
            [
                f64::from(p[0] as i8) * full / 127.0,
                f64::from(p[1] as i8) * full / 127.0,
            ]
        })
        .collect()
}

impl Bench {
    fn new() -> Self {
        let dir = tempfile::tempdir().unwrap();
        let mut lease = WatchSnapshotLease::new();
        lease.bind(dir.path()).unwrap();
        let meter = publication();
        Self {
            marker: owner_marker_path(dir.path(), lease.owner_id()).unwrap(),
            _dir: dir,
            lease,
            source: Arc::downgrade(&meter),
            meter,
            writer: Writer::default(),
            allowed: Cell::new(true),
            owned: Cell::new(true),
            start: (Instant::now(), SystemTime::now()),
        }
    }

    fn at(&self, ms: u64) -> Instant {
        self.start.0 + Duration::from_millis(ms)
    }

    fn wall(&self, ms: u64) -> SystemTime {
        self.start.1 + Duration::from_millis(ms)
    }

    fn ask_path(&self) -> PathBuf {
        self.marker.with_extension("space.ask")
    }

    /// Kirin OS touches its empty file; `offset_ms` is relative to the bench start.
    fn ask(&self, offset_ms: i64) {
        let file = std::fs::File::create(self.ask_path()).unwrap();
        let by = Duration::from_millis(offset_ms.unsigned_abs());
        let at = if offset_ms < 0 {
            self.start.1 - by
        } else {
            self.start.1 + by
        };
        file.set_modified(at).unwrap();
    }

    fn sync(&mut self, ms: u64) {
        let (now, wall) = (self.at(ms), self.wall(ms));
        self.writer.sync(
            Some(Target {
                marker: &self.marker,
                owner: uuid::Uuid::parse_str(self.lease.owner_id()).unwrap(),
                source: &self.source,
            }),
            now,
            wall,
            || self.allowed.get(),
            || self.owned.get(),
        );
    }

    fn push(&self, ms: u64, samples: &[f64]) {
        self.meter
            .space
            .push(samples, 2, Some((0, 1)), 48_000, self.at(ms));
    }

    fn read(&self) -> Option<Value> {
        let bytes = std::fs::read(self.marker.with_extension("space.json")).ok()?;
        assert!(bytes.len() <= MAX_WIRE_BYTES, "{}", bytes.len());
        Some(serde_json::from_slice(&bytes).unwrap())
    }

    /// Asked, fed and written at `ms`.
    fn shown(&mut self, ms: u64) {
        self.allowed.set(true);
        self.owned.set(true);
        self.ask(ms as i64);
        self.sync(ms);
        self.push(ms, &block(music));
        self.sync(ms + 60);
        assert!(self.read().is_some(), "at {ms}");
    }
}

#[test]
fn without_the_ask_file_nothing_is_kept_or_written() {
    let mut b = Bench::new();
    for ms in [0, 250, 500] {
        b.sync(ms);
        assert!(!b.meter.space.wanted());
        b.push(ms, &block(music));
        assert_eq!(b.meter.space.newest(), None);
        assert_eq!(b.read(), None);
    }
}

#[test]
fn an_asked_row_writes_the_newest_window_with_its_own_time() {
    let mut b = Bench::new();
    b.ask(0);
    b.sync(0);
    assert!(b.meter.space.wanted());
    assert_eq!(b.read(), None, "nothing heard yet");
    b.push(10, &block(music));
    b.sync(30);
    let wire = b.read().unwrap();
    assert_eq!(wire["v"], 1);
    assert_eq!(wire["owner"], b.lease.owner_id());
    assert_eq!(wire["seq"], 1);
    assert_eq!(
        wire["sampled_at_ms"],
        super::super::super::meter_display::unix_ms(b.wall(10)).unwrap()
    );
    assert_eq!(wire.as_object().unwrap().len(), 5);
    assert_eq!(wire["space"].as_object().unwrap().len(), 3);
    assert_eq!(wire["space"]["window_ms"], 80);
    assert_eq!(restored(&wire).len(), 1024);
    b.sync(200);
    assert_eq!(
        b.read().unwrap()["seq"],
        1,
        "the same window is written once"
    );
}

#[test]
fn only_a_current_plain_file_opens_space() {
    for (offset_ms, open) in [
        (-2_900, true),
        (-3_100, false),
        (1_900, true),
        (2_100, false),
        (-60_000, false),
    ] {
        let mut b = Bench::new();
        b.ask(offset_ms);
        b.sync(0);
        assert_eq!(b.meter.space.wanted(), open, "{offset_ms} ms");
    }
    let mut b = Bench::new();
    std::fs::create_dir(b.ask_path()).unwrap();
    b.sync(0);
    assert!(!b.meter.space.wanted(), "a directory is not an ask");
    #[cfg(unix)]
    {
        let mut b = Bench::new();
        let real = b.marker.with_extension("elsewhere");
        std::fs::write(&real, b"").unwrap();
        std::os::unix::fs::symlink(&real, b.ask_path()).unwrap();
        b.sync(0);
        assert!(!b.meter.space.wanted(), "a link is not followed");
    }
}

#[test]
fn an_ask_that_stops_or_disappears_removes_the_file_and_the_samples() {
    let mut b = Bench::new();
    b.shown(0);
    std::fs::remove_file(b.ask_path()).unwrap();
    b.sync(100);
    assert!(b.read().is_some(), "looked at only every 200 ms");
    b.sync(201);
    assert_eq!(b.read(), None);
    assert!(!b.meter.space.wanted());
    assert_eq!(b.meter.space.newest(), None);

    let mut b = Bench::new();
    b.shown(0);
    b.push(3_300, &block(music));
    b.sync(3_300);
    assert_eq!(b.read(), None, "Kirin OS stopped touching the file");
    assert!(!b.meter.space.wanted());
}

#[test]
fn a_forbidden_moment_removes_the_file_and_forgets_what_was_heard() {
    // BLIND, stop, silence, offline render, another pair or format.
    let mut b = Bench::new();
    b.shown(0);
    b.allowed.set(false);
    b.sync(70);
    assert_eq!(b.read(), None);
    b.allowed.set(true);
    b.sync(130);
    assert_eq!(b.read(), None, "nothing from before may come back");
}

#[test]
fn losing_the_lease_the_route_or_the_worker_removes_the_file() {
    let mut b = Bench::new();
    b.shown(0);
    b.owned.set(false);
    b.push(70, &block(music));
    b.sync(130);
    assert_eq!(b.read(), None, "a lost lease ends the frame before it");

    let mut b = Bench::new();
    b.shown(0);
    b.writer.sync(None, b.at(70), b.wall(70), || true, || true);
    assert_eq!(b.read(), None, "no route: closed engine or BLIND");
    assert!(!b.meter.space.wanted());

    let mut b = Bench::new();
    b.shown(0);
    b.writer = Writer::default();
    assert_eq!(b.read(), None, "the worker ended");
    assert!(!b.meter.space.wanted());

    let mut b = Bench::new();
    b.shown(0);
    b.meter = publication();
    b.sync(70);
    assert_eq!(b.read(), None, "the meter is gone");
}

#[test]
fn an_old_window_silence_and_other_layouts_remove_the_file() {
    let mut b = Bench::new();
    b.shown(0);
    b.sync(249);
    assert!(b.read().is_some());
    b.sync(250);
    assert_eq!(b.read(), None, "250 ms old");

    let mut b = Bench::new();
    b.shown(0);
    b.push(70, &block(|_| [0.0, 0.0]));
    b.sync(130);
    assert_eq!(b.read(), None, "digital silence has no picture");

    for (channels, samples) in [(1, vec![0.25; 3_840]), (6, vec![0.25; 6 * 3_840])] {
        let mut b = Bench::new();
        b.shown(0);
        b.meter
            .space
            .push(&samples, channels, None, 48_000, b.at(70));
        b.sync(130);
        assert_eq!(b.read(), None, "{channels} channels");
    }

    let mut b = Bench::new();
    b.shown(0);
    b.meter.space.clear(); // pause, gap, invalid PCM, offline
    b.sync(130);
    assert_eq!(b.read(), None);
}

#[test]
fn never_more_than_twenty_files_in_a_second() {
    let mut b = Bench::new();
    let mut seqs = std::collections::BTreeSet::new();
    for ms in (0..1_000).step_by(4) {
        if ms % 500 == 0 {
            b.ask(ms as i64);
        }
        b.push(ms, &block(music));
        b.sync(ms);
        if let Some(wire) = b.read() {
            seqs.insert(wire["seq"].as_u64().unwrap());
        }
    }
    assert!((18..=20).contains(&seqs.len()), "{}", seqs.len());
}

/// An independent calculation: the axes, the 80 ms window and even spacing written out again.
fn expected(samples: &[f64]) -> (f64, Vec<[f64; 2]>) {
    let picked: Vec<[f64; 2]> = (0..1024)
        .map(|i| {
            let frame = i * 3_840 / 1024;
            let (l, r) = (
                f64::from(samples[2 * frame] as f32),
                f64::from(samples[2 * frame + 1] as f32),
            );
            [-(l - r) / 2.0, (l + r) / 2.0]
        })
        .collect();
    let full = picked.iter().flatten().fold(0.0_f64, |m, v| m.max(v.abs()));
    (full, picked)
}

fn written(samples: &[f64]) -> Value {
    let mut b = Bench::new();
    b.ask(0);
    b.sync(0);
    b.push(0, samples);
    b.sync(10);
    let wire = b.read().unwrap();
    let (full, points) = expected(samples);
    assert!((wire["space"]["full"].as_f64().unwrap() - full).abs() <= full * 1e-6);
    for (got, want) in restored(&wire).iter().zip(&points) {
        for axis in 0..2 {
            assert!((got[axis] - want[axis]).abs() <= full * 0.5 / 127.0 + 1e-6);
        }
    }
    wire
}

fn noise(seed: u64, i: usize) -> f64 {
    // SplitMix64: repeatable, and two seeds give unrelated sequences.
    let mut z = seed.wrapping_add((i as u64 + 1).wrapping_mul(0x9E37_79B9_7F4A_7C15));
    z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    ((z ^ (z >> 31)) >> 11) as f64 / (1_u64 << 53) as f64 - 0.5
}

#[test]
fn left_only_right_only_mono_antiphase_and_uncorrelated_point_where_they_should() {
    let left = written(&block(|i| [0.8 * tone(i, 500.0), 0.0]));
    let right = written(&block(|i| [0.0, 0.8 * tone(i, 500.0)]));
    let mono = written(&block(|i| [0.6 * tone(i, 500.0); 2]));
    let anti = written(&block(|i| [0.6 * tone(i, 500.0), -0.6 * tone(i, 500.0)]));
    // x to the right, y up: left only falls from upper left to lower right.
    assert!(restored(&left).iter().all(|[x, y]| (x + y).abs() < 1e-9));
    assert!(restored(&right).iter().all(|[x, y]| (x - y).abs() < 1e-9));
    assert!(restored(&mono).iter().all(|[x, _]| *x == 0.0));
    assert!(restored(&anti).iter().all(|[_, y]| *y == 0.0));
    for (wire, full) in [(&left, 0.4), (&right, 0.4), (&mono, 0.6), (&anti, 0.6)] {
        assert!((wire["space"]["full"].as_f64().unwrap() - full).abs() < 0.01);
    }
    let apart = restored(&written(&block(|i| [noise(1, i), noise(2, i)])));
    let sum = |f: fn(&[f64; 2]) -> f64| apart.iter().map(f).sum::<f64>();
    let (xx, yy, xy) = (
        sum(|p| p[0] * p[0]),
        sum(|p| p[1] * p[1]),
        sum(|p| p[0] * p[1]),
    );
    assert!((xx / yy - 1.0).abs() < 0.2, "a round cloud: {}", xx / yy);
    assert!((xy / (xx * yy).sqrt()).abs() < 0.1);
}

#[test]
fn the_widest_numbers_stay_inside_the_size_limit() {
    let mut b = Bench::new();
    b.writer.seq = u64::MAX - 1;
    b.ask(0);
    b.sync(0);
    b.push(
        0,
        &block(|i| [noise(3, i) * 1.234_567e-7, noise(4, i) * 1e-7]),
    );
    b.sync(10);
    let bytes = std::fs::read(b.marker.with_extension("space.json")).unwrap();
    println!("SPACE file, widest numbers: {} bytes", bytes.len());
    assert!(bytes.len() <= MAX_WIRE_BYTES);
}

#[test]
fn one_frame_takes_little_time() {
    let mut b = Bench::new();
    b.ask(0);
    b.sync(0);
    b.push(0, &block(music));
    let rounds = 2_000_u32;
    let mut pairs = [[0.0; 2]; MAX_POINTS];
    let start = Instant::now();
    for _ in 0..rounds {
        let (count, ..) = b.meter.space.take(&mut pairs).unwrap();
        let (full, points) = encode(&pairs[..count]).unwrap();
        std::hint::black_box(
            serde_json::to_vec(&Wire {
                v: 1,
                owner: uuid::Uuid::nil().to_string(),
                seq: 1,
                sampled_at_ms: 1_700_000_000_000,
                space: Points {
                    window_ms: WINDOW_MS,
                    full,
                    points,
                },
            })
            .unwrap(),
        );
    }
    let build = start.elapsed() / rounds;
    let chunk = block(music);
    let start = Instant::now();
    for _ in 0..rounds {
        b.meter.space.push(&chunk, 2, Some((0, 1)), 48_000, start);
    }
    let push = start.elapsed() / rounds;
    let start = Instant::now();
    for n in 0..200_u64 {
        b.push(n * 60, &chunk);
        b.ask((n * 60) as i64);
        b.sync(n * 60);
    }
    let with_file = start.elapsed() / 200;
    println!("SPACE frame: build {build:?}, keep 80 ms {push:?}, with file and ask {with_file:?}");
}

#[path = "fast_space_sample_tests.rs"]
mod samples;
