// The C++ writer hands over a needle clamped at zero with the model's own signed velocity.
#[test]
fn clamped_needle_keeps_v1_batch_and_post_receipt_while_a_negative_one_has_no_receipt() {
    static NEEDLE_CLOCK: AtomicU64 = AtomicU64::new(BEGIN_NS);
    extern "C" fn clock() -> u64 {
        std::panic::catch_unwind(|| NEEDLE_CLOCK.load(SeqCst)).unwrap_or(0)
    }
    let dir = tempfile::tempdir().unwrap();
    let mut lease = WatchSnapshotLease::new();
    lease.bind(dir.path()).unwrap();
    let route = bound(lease.owner_id(), dir.path(), Instant::now());
    let vu = LiveVu::default();
    vu.bind_realtime_clock(clock);
    let wall = UNIX_EPOCH + Duration::from_secs(1_700_000_000);
    let values = [0.0, 0.0, -0.002, -0.002, 0.04];
    vu.publish_batch(BEGIN_NS, 2, values, BEGIN_NS, &[[16_667, 0, 0, -20, -20]]);
    let bytes = encode_v1_with_optional_batch(&vu.read(&route, wall).unwrap()).unwrap();
    let wire: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
    assert_eq!(wire["position"], serde_json::json!([0.0, 0.0]));
    assert_eq!(wire["velocity"], serde_json::json!([-0.002, -0.002]));
    assert_eq!(wire["batch"]["points"][0][1], 0);
    assert!(vu.receipt(&route, SignalState::Active, wall).is_some());
    // Why the writer clamps: the receipt refuses the model's raw undershoot.
    vu.publish(BEGIN_NS, 2, [-0.002, 0.0, -0.002, 0.0, 0.04]);
    assert!(vu.receipt(&route, SignalState::Active, wall).is_none());
}

// A directory in the needle file's place makes every write fail.
#[test]
fn failing_first_needle_rings_the_post_rarely_and_recovers() {
    extern "C" fn clock() -> u64 {
        std::panic::catch_unwind(|| BEGIN_NS).unwrap_or(0)
    }
    let dir = tempfile::tempdir().unwrap();
    let mut lease = WatchSnapshotLease::new();
    lease.bind(dir.path()).unwrap();
    let path = bound(lease.owner_id(), dir.path(), Instant::now()).path;
    std::fs::create_dir_all(&path).unwrap();
    let meta = Arc::new(super::super::WatchMetadata::default());
    meta.fast_vu.bind_clock(clock);
    let pulse = Arc::new(super::super::WatchPulse::new(&meta));
    let signal = Arc::new(crate::SignalStateWord::new(SignalState::Active));
    let tracker = Arc::new(crate::record_take::RecordTakeTracker::default());
    let mut sidecar = Sidecar::default();
    let watch = dir.path().join("post.json");
    let maintain = |sidecar: &mut Sidecar| {
        let sources = Sources {
            pulse: Some(&pulse),
            signal: Some(&signal),
            tracker: Some(&tracker),
            audition: None,
            v2: None,
            freq: None,
            space: None,
        };
        sidecar.maintain(&watch, lease.owner_id(), &meta, sources, true);
    };
    let rings = |sidecar: &mut Sidecar, span: Duration| {
        let start = Instant::now();
        let mut count = 0;
        while start.elapsed() < span {
            maintain(sidecar);
            meta.fast_vu
                .publish(BEGIN_NS, 2, [0.2, 0.2, 0.0, 0.0, 0.01]);
            count += u32::from(pulse.take());
            std::thread::sleep(Duration::from_millis(60));
        }
        count
    };
    // The state edge, then 0, 100, 300, 700 and 1500 ms. Unspaced, every look finds one.
    let failing = rings(&mut sidecar, Duration::from_millis(1_800));
    assert!((2..=7).contains(&failing), "rings while failing: {failing}");
    std::fs::remove_dir(&path).unwrap();
    let recovered = rings(&mut sidecar, Duration::from_millis(900));
    assert!(path.is_file(), "the write resumes at once");
    assert!(
        (1..=2).contains(&recovered),
        "rings on recovery: {recovered}"
    );
}
