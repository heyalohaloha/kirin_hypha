// A fake callback/worker clock drives the real v1 slot, encoder and guarded
// atomic temp-file commit. There is no worker thread, host timing or reader.
// Windows means the 12 ms target sampled on this test's temp filesystem; it
// is not evidence for a shared-memory VU sender or Windows timer/rename.
use super::*;

#[test]
fn an_old_v1_file_does_not_keep_the_v2_producer_ready() {
    assert!(!written_belongs_to_binding(22, 44)); // same pathname, old binding
    assert!(!written_belongs_to_binding(22, 45)); // previous snapshot before an in-flight publication
    assert!(written_belongs_to_binding(23, 45)); // newer snapshot in the current binding
}

const BASE: u64 = 6_000_000_000;
const RATE: u64 = 48_000;
const MS: u64 = 1_000_000;
const START_MS: u64 = 2_000;
const END_MS: u64 = 4_000;
static CLOCK_NS: AtomicU64 = AtomicU64::new(BASE);

extern "C" fn cadence_clock() -> u64 {
    std::panic::catch_unwind(|| CLOCK_NS.load(SeqCst)).unwrap_or(0)
}

#[test]
fn n878_cadence_counts_renames_not_batches_or_expired_ingress() {
    let to_ns = |frame| frame * 1_000_000_000 / RATE;
    let wall = UNIX_EPOCH + Duration::from_secs(1_700_000_000);
    for (name, period) in [("mac-v1", 16), ("win-v1-target", 12)] {
        for frames in [64u64, 512, 2048, 8192] {
            for processing in [("fast", MS), ("buffer-late", to_ns(frames))] {
                let dir = tempfile::tempdir().unwrap();
                let mut lease = WatchSnapshotLease::new();
                lease.bind(dir.path()).unwrap();
                let route = bound(lease.owner_id(), dir.path(), Instant::now());
                let slot = LiveVu::default();
                slot.bind_clock(cadence_clock);
                let mut written = None;
                let mut next_frame = 0;
                let mut commits = Vec::new();
                let mut points = 0usize;
                let mut expired_ticks = 0;
                let step = RATE.div_ceil(60).max(frames.div_ceil(9));
                let batch: Vec<[i32; 5]> = (step..frames)
                    .step_by(step as usize)
                    .map(|f| [(to_ns(f) / 1000) as i32, 2_000, 2_100, 0, 0])
                    .collect();
                for at in (0..END_MS).step_by(period) {
                    let now = at * MS;
                    while to_ns(next_frame) + processing.1 <= now {
                        let ns = BASE + to_ns(next_frame);
                        slot.publish_batch(
                            ns,
                            2,
                            [0.2, 0.21, 0.0, 0.0, frames as f64 / RATE as f64],
                            ns,
                            &batch,
                        );
                        next_frame += frames;
                    }
                    CLOCK_NS.store(BASE + now, SeqCst);
                    let Some(wire) = slot.read(&route, wall + Duration::from_millis(at)) else {
                        expired_ticks += u32::from(at >= START_MS);
                        continue;
                    };
                    if same_written(written.as_ref(), &route, wire.seq) {
                        continue;
                    }
                    let wire_bytes = encode_v1_with_optional_batch(&wire).unwrap();
                    vu_commit_reason::classify(
                        || route.live_lease() && slot.sample_age(wire.source_ns).is_some(),
                        |guard| {
                            crate::atomic_file::write_bytes_atomic_if(
                                &route.path,
                                &wire_bytes,
                                guard,
                            )
                        },
                    )
                    .unwrap();
                    assert_eq!(std::fs::read(&route.path).unwrap(), wire_bytes);
                    written = Some((route.path.clone(), route.format, wire.seq));
                    if at >= START_MS {
                        commits.push((at, BASE + now - wire.source_ns));
                        points += 1 + wire.batch.as_ref().map_or(0, |b| b.points.len());
                    }
                }
                let gap = commits.windows(2).map(|w| w[1].0 - w[0].0).max();
                let age = commits.iter().map(|w| w.1).max();
                let hz = commits.len() as f64 / 2.0;
                assert!(age.is_none_or(|t| t < 75 * MS));
                match (frames, processing.0) {
                    (8192, "buffer-late") => {
                        assert!(commits.is_empty() && points == 0 && expired_ticks > 0);
                    }
                    (8192, _) => {
                        assert!(hz > 0.0 && hz < 7.0 && gap.unwrap() > 100);
                        assert!(
                            points > commits.len(),
                            "batch points cannot count as renames"
                        );
                    }
                    (2048, _) => assert!(hz < 30.0 && points > commits.len()),
                    (_, _) => assert!(hz >= 30.0 && gap.unwrap() < 34 && points == commits.len()),
                }
                println!(
                    "N878_V1 {name} {frames} {} {} {hz:.2} {} {} {points} {expired_ticks}",
                    processing.0,
                    commits.len(),
                    gap.map_or("-".into(), |g| g.to_string()),
                    age.map_or("-".into(), |n| format!("{:.3}", n as f64 / MS as f64)),
                );
            }
        }
    }
}

#[test]
fn n1310_retains_all_eight_v1_points_with_wide_schema_values() {
    let wire = Wire {
        v: 1,
        source_ns: 2_000_000,
        measured_ns: 2_000_000,
        owner: "a0000000-0000-4000-8000-000000000001".to_owned(),
        seq: 9_007_199_254_740_991, // current reader uses safe JSON integers
        sampled_at_ms: 9_007_199_254_740_980,
        channels: 2,
        ahead_seconds: 0.8734567801234567,
        position: [Some(63.01020304050607), Some(62.032_908_701_234_57)],
        velocity: [Some(-999999.9999999998), Some(-999999.9999999999)],
        batch: Some(WireBatch {
            origin_before_snapshot_us: 74_998,
            age_at_projection_us: 74_999,
            points: (0..8)
                .map(|i| [100_001 + i, 640_000, 640_000, -100_000_000, -100_000_000])
                .collect(),
        }),
    };
    let bytes = encode_v1_with_optional_batch(&wire).expect("compact valid v1 batch");
    assert!(bytes.len() <= MAX_WIRE_BYTES);
    let value: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
    let points = value["batch"]["points"].as_array().expect("retained batch");
    assert_eq!(points.len(), BATCH_POINTS);
    for (i, point) in points.iter().enumerate() {
        assert_eq!(point[0].as_i64(), Some(100_001 + i as i64));
    }
}
