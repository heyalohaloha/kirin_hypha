// The real owner and needle worker: SPACE follows the ask file, not the plugin window.
use super::*;
use crate::channel_layout::ChannelLayout;
use serde_json::Value;

#[test]
fn space_reaches_its_own_file_only_while_it_is_asked_for() {
    let metadata = Arc::new(WatchMetadata::default());
    metadata.bind_live_vu_realtime_clock(live_clock);
    let signal = Arc::new(SignalStateWord::new(SignalState::Active));
    let mut meter = MeterSession::new(48_000, ChannelLayout::stereo()).unwrap();
    let source = Arc::new(MeterSessionPublication::new(meter.snapshot()));
    let mut io = fixture(metadata.clone(), signal.clone(), source.clone(), None);
    look(&io);
    let tick = io.service();
    let folder = io.snapshot.kirin_root().join(tick.project_hash);
    let post = folder.join(tick.instance_id).join("post.json");
    let owner = serde_json::from_slice::<Value>(&std::fs::read(&post).unwrap()).unwrap()
        ["watch_owner_id"]
        .as_str()
        .unwrap()
        .to_owned();
    let marker =
        crate::watch_snapshot_lease::owner_marker_path(post.parent().unwrap(), &owner).unwrap();
    let (ask, file) = (
        marker.with_extension("space.ask"),
        marker.with_extension("space.json"),
    );
    let shutdown = AtomicBool::new(false);
    let block: Vec<f64> = (0..2_400)
        .flat_map(|i| {
            let v = 0.3 * (f64::from(i) * 0.05).sin();
            [v, v * 0.5]
        })
        .collect();
    // One drain of the measurement side every 50 ms while the meter runs.
    let mut play = |laps: u32, asking: bool| {
        let mut seen = std::collections::BTreeSet::new();
        for lap in 0..laps {
            if asking && lap % 20 == 0 {
                std::fs::write(&ask, b"").unwrap();
            }
            look(&io);
            assert!(meter.push_active(&block));
            source.publish_meter_feed(meter.snapshot(), true);
            source
                .space
                .push(&block, 2, Some((0, 1)), 48_000, Instant::now());
            metadata.publish_live_vu(live_clock(), 2, [0.1, 0.1, 0., 0., 0.05]);
            io.wait_with_watch(Duration::from_millis(50), &shutdown);
            if lap % 2 == 1 {
                io.service();
            }
            if let Ok(bytes) = std::fs::read(&file) {
                let wire: Value = serde_json::from_slice(&bytes).unwrap();
                assert_eq!(wire["owner"], owner.as_str());
                seen.insert(wire["seq"].as_u64().unwrap());
            }
        }
        seen.len()
    };
    assert_eq!(play(12, false), 0, "no ask, no file");
    assert!(!source.space.wanted());
    let asked = play(30, true);
    println!("SPACE files seen in about 1.5 s: {asked}");
    assert!(asked >= 5, "{asked}");
    std::fs::remove_file(&ask).unwrap();
    play(8, false);
    assert!(!file.exists(), "Kirin OS stopped looking");
    assert!(!source.space.wanted());
    assert!(play(20, true) > 0);
    crate::store_signal_state(&signal, SignalState::Inactive);
    metadata.publish_live_vu_stop(live_clock());
    for _ in 0..20 {
        if !file.exists() {
            break;
        }
        io.wait_with_watch(Duration::from_millis(100), &shutdown);
    }
    assert!(!file.exists(), "a stopped picture is not a live one");
    drop(io);
    assert!(!folder.exists(), "the closed runtime left its folders");
}
