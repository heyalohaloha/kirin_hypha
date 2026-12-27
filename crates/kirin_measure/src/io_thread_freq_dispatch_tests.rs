// The real owner, analysis worker and needle worker, on the machine's own clock.
use super::*;
use crate::channel_layout::ChannelLayout;
use crate::watch_link::Measurement;
use serde_json::Value;
use std::collections::BTreeSet;

/// Two files written at one rate differ by a curve now and then, never by a growing number.
fn ahead(fast: usize, slow: usize) -> bool {
    fast >= 6 && fast >= slow + 3
}

#[test]
fn the_open_spectrum_reaches_its_own_file_and_leaves_with_the_sound() {
    let metadata = Arc::new(WatchMetadata::default());
    metadata.bind_live_vu_realtime_clock(live_clock);
    metadata.set_measurement(Some(Measurement::TwoMix));
    let signal = Arc::new(SignalStateWord::new(SignalState::Active));
    let mut meter = MeterSession::new(48_000, ChannelLayout::stereo()).unwrap();
    let source = Arc::new(MeterSessionPublication::new(meter.snapshot()));
    let spectrum = crate::SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    assert!(spectrum.set_enabled(true));
    let mut io = fixture(
        metadata.clone(),
        signal.clone(),
        source.clone(),
        Some(spectrum.clone()),
    );
    look(&io);
    let tick = io.service();
    let folder = io.snapshot.kirin_root().join(tick.project_hash);
    let post = folder.join(tick.instance_id).join("post.json");
    let json =
        |path: &std::path::Path| serde_json::from_slice::<Value>(&std::fs::read(path).ok()?).ok();
    let owner = json(&post).unwrap()["watch_owner_id"]
        .as_str()
        .unwrap()
        .to_owned();
    let marker =
        crate::watch_snapshot_lease::owner_marker_path(post.parent().unwrap(), &owner).unwrap();
    let file = marker.with_extension("freq.json");
    let (blocks, frames) = (150u32, 512usize);
    let span = Duration::from_nanos(512_000_000_000 / 48_000);
    let shutdown = AtomicBool::new(false);
    let (fast, slow) = std::thread::scope(|scope| {
        let (own_file, post_file) = (file.clone(), post.clone());
        let played = scope.spawn(move || {
            let (mut fast, mut slow) = (BTreeSet::new(), BTreeSet::new());
            let start = Instant::now();
            for k in 0u32.. {
                let block: Vec<f32> = (0..frames)
                    .flat_map(|i| {
                        let n = (k as usize * frames + i) as f32;
                        let level = 0.1 + 0.4 * (n / 48_000.0).fract();
                        [level * (n * 0.13).sin(); 2]
                    })
                    .collect();
                let wide: Vec<f64> = block.iter().map(|v| f64::from(*v)).collect();
                assert!(meter.push_active(&wide));
                source.publish_meter_feed(meter.snapshot(), true);
                spectrum.push_block_from_audio(&block, 2, Some(i64::from(k) * 512));
                // A starved reader would lose the block and restart its curve; this is not under test.
                assert!(spectrum.wait_for_input_for_test(Duration::from_secs(10)));
                let stamp = live_clock();
                metadata.publish_live_vu(stamp, 2, [0.1, 0.2, 0., 0., span.as_secs_f64()]);
                if let Some(wire) = json(&own_file) {
                    assert_eq!(wire["owner"], owner.as_str());
                    fast.insert(wire["spectrum"]["bands"].as_str().unwrap().to_owned());
                }
                if let Some(bands) = json(&post_file)
                    .and_then(|v| Some(v["mix_display"]["spectrum"]["bands"].as_str()?.to_owned()))
                {
                    slow.insert(bands);
                }
                if let Some(rest) = (start + span * (k + 1)).checked_duration_since(Instant::now())
                {
                    std::thread::sleep(rest);
                }
                // 1.6 s is enough on a free machine. A busy one plays on until it has drawn a few
                // curves; the 30 s are only a guard against hanging.
                let drawn = k + 1 >= blocks && ahead(fast.len(), slow.len());
                if drawn || start.elapsed() > Duration::from_secs(30) {
                    break;
                }
            }
            crate::store_signal_state(&signal, SignalState::Inactive);
            metadata.publish_live_vu_stop(live_clock());
            (fast.len(), slow.len())
        });
        while !played.is_finished() {
            io.wait_with_watch(Duration::from_millis(100), &shutdown);
            look(&io);
            if !played.is_finished() {
                io.service();
            }
        }
        let counted = played.join().unwrap();
        for _ in 0..20 {
            if !file.exists() {
                break;
            }
            io.wait_with_watch(Duration::from_millis(100), &shutdown);
        }
        assert!(!file.exists(), "a stopped curve is not a live one");
        counted
    });
    println!("FREQ frames seen: own file {fast}, post.json {slow}");
    // Counted, not timed: a slow machine draws fewer of both, never more of the slow one.
    assert!(ahead(fast, slow), "own file {fast}, post.json {slow}");
    drop(io);
    assert!(!folder.exists(), "the closed runtime left its folders");
}
