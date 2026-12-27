#![cfg(feature = "native-test-support")]
//! Real paired Record while the DAW plays a realtime LOOP. Every wrap starts a new capture epoch;
//! the live meters and the Record summary must follow every captured frame, never only the first
//! pass, and the record lists every pass. Simulated clock facts (a project timeline that wraps and
//! a continuous host counter), independent of actual DAW acceptance. A post-bounce position jump
//! retains its own contract.
#[allow(dead_code)]
mod record_loop_host;

use kirin_hypha_ffi::{channel_abi::ChannelLayout, KirinHyphaEngine};
use record_loop_host::*;
use std::time::Instant;

/// The record explains the Record's length: the TRACE is the first pass, every later pass is listed
/// with its host range and accepted frames, and a LOOP wrap degrades nothing.
fn explain_passes(role: &str, member: &serde_json::Value) -> (usize, u64) {
    let Some(passes) = member["keep_passes"].as_array() else {
        return (0, 0); // A Record that never left its first pass lists nothing.
    };
    let field = |pass: &serde_json::Value, key: &str| pass[key].as_i64().expect(key);
    let first = passes
        .iter()
        .find(|pass| pass["in_trace"] == true)
        .expect("selected TRACE pass");
    assert_eq!(
        passes
            .iter()
            .filter(|pass| pass["in_trace"] == true)
            .count(),
        1
    );
    assert!(first["trace_excluded_reason"].is_null());
    let wraps = passes
        .iter()
        .filter(|pass| pass["trace_excluded_reason"] == "loop_wrap")
        .count();
    let mut total = 0;
    for pass in passes {
        let frames = field(pass, "frames");
        assert_eq!(
            frames,
            field(pass, "host_end_position_samples") - field(pass, "host_start_position_samples"),
            "{role} pass frames are its host range"
        );
        assert_eq!(
            pass["summary_frames"], pass["frames"],
            "{role} realtime passes reach the summary"
        );
        total += frames as u64;
    }
    let trace_frames = member["frames"].as_array().expect("TRACE").len() as i64;
    assert!(
        trace_frames * 4_800 <= field(first, "frames") + 4_800,
        "{role} TRACE stays within its first pass"
    );
    assert_eq!(
        member["integrity_degraded"],
        false,
        "{role} a LOOP wrap degrades nothing: {} dropped={} passes={} trace={} first={}",
        member["integrity_reasons"],
        member["dropped_samples"],
        passes.len(),
        trace_frames,
        field(first, "frames")
    );
    (wraps, total)
}

#[test]
#[ignore = "slow: real PRE/POST Record across realtime LOOP wraps"]
fn record_follows_every_pass_of_a_realtime_loop() {
    let sandbox = tempfile::tempdir().unwrap();
    let _storage = StorageRoot::set(sandbox.path());
    let paths = kirin_measure::PlatformPaths::default_current()
        .unwrap()
        .storage;
    assert!(
        paths.kirin_os_root.starts_with(sandbox.path()),
        "test storage stays in the sandbox"
    );
    std::fs::create_dir_all(&paths.kirin_os_root).unwrap();
    std::fs::write(paths.primary_path(), br#"{"schema_version":"1.0","installation_id":"record-loop-fixture","hardware_id":"hw","hardware_components":{"iop":"a","sn":"b","bd":"c"},"machine_signature":"sig","license":"os","created_at":"2026-06-09T00:00:00Z","last_verified_at":"2026-06-09T00:00:00Z"}"#).unwrap();
    let pre = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    pre.set_identity(
        "loop-pre".into(),
        "loop-project".into(),
        "".into(),
        "mix".into(),
    );
    pre.set_license(0); // Os, before the writers start (FFI order)
    pre.enable_pre_writes();
    let post = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    post.set_identity(
        "loop-post".into(),
        "loop-project".into(),
        "".into(),
        "output".into(),
    );
    post.set_license(0); // Os, before the writers start (FFI order)
    post.enable_post_writes();
    post.set_pair_target("mix".into());
    let mut host = Host {
        position: 0,
        counter: 0,
        blocks: 0,
        start: Instant::now(),
        cycle: false,
        wrapped: false,
    };
    // Positive control: before any Record the pair joins only identical windows.
    let mut zero_before = DeltaReturn::default();
    let mark = host.mark();
    while zero_before.polls < 300
        || (!zero_before.returned() && host.played_since(&mark) < MEASURED_RUN_BLOCKS)
    {
        host.play_measured(&pre, &post, 0.0, &mark);
        zero_before.note(zero_delta(&post));
    }
    zero_before.assert_returned("LEVEL Δ is available before the Record");
    host.cycle = true;
    host.position = 0;
    for _ in 0..150 {
        host.play(&pre, &post, QUIET);
    }
    assert!(
        post.start_record_fixture(),
        "unique private PRE accepted Record"
    );
    host.arm(&pre, &post, QUIET);

    // Record across four realtime passes; the level rises after the first wrap, as a fader would.
    let record_mark = host.mark();
    let meter_before = post
        .poll_meter_session()
        .expect("meter session")
        .active_frames;
    let mut level = QUIET;
    let mut wraps = 0;
    let mut record_frames = 0_u64;
    let mut record_delta = DeltaReturn::default();
    for _ in 0..750 {
        if host.play(&pre, &post, level) {
            wraps += 1;
            level = LOUD;
        }
        record_frames += BLOCK as u64;
        record_delta.note(zero_delta(&post));
    }
    assert!(wraps >= 3, "the Record spans several cycle wraps");

    // Live display: the meter session catches up with every frame played in the Record (the
    // Measure Thread may lag; it never stops at a wrap), and the live LEVEL follows the audio.
    // The Record goes on meanwhile, so the matched Δ is still read inside it. Playback leaves the
    // cycle here: while a lagging side is still measuring the previous pass, the same positions
    // are never compared, so the Δ returns once both sides measure the same new audio. The rest
    // of the Record is paced by the measurement, so a slow host (background QoS) checks it too.
    host.cycle = false;
    let linear = host.mark();
    let mut advanced = 0;
    loop {
        advanced = post
            .poll_meter_session()
            .map_or(advanced, |m| m.active_frames.saturating_sub(meter_before));
        let ran_out = host.played_since(&record_mark) >= 750 + MEASURED_RUN_BLOCKS;
        if (advanced >= record_frames && record_delta.returned()) || ran_out {
            break;
        }
        host.play_measured(&pre, &post, LOUD, &linear);
        record_delta.note(zero_delta(&post));
    }
    record_delta.assert_returned("the matched LEVEL Δ stays available through the Record");
    assert!(
        advanced >= record_frames,
        "the meter session advances through every wrap: {advanced} of {record_frames}"
    );
    // SHARP is measured for the TRACE pass only: a later pass of the Record shows no frozen take
    // value next to its live LEVEL in the Record display.
    let display = std::iter::repeat_with(|| post.poll_record_display())
        .flatten()
        .next()
        .expect("Record display");
    let measure = display.measure.expect("Record display measure");
    assert!(
        measure.lufs_m.is_some() && measure.sharpness.is_none(),
        "a later pass carries no Phase D value: M {:?} SHARP {:?}",
        measure.lufs_m,
        measure.sharpness
    );
    let live = post.poll_result().expect("live result");
    let live_m = live.lufs_m.expect("live LUFS-M");
    assert!(
        live_m > -12.0,
        "live LEVEL shows the louder later passes: {live_m}"
    );
    // Record summary: I and Max TP describe the whole Record, as the README promises.
    let summary = post.poll_session().expect("Record summary");
    let record_tp = summary.max_true_peak.expect("Record Max TP");
    assert!(
        record_tp > -10.0,
        "Record Max TP includes the later passes: {record_tp}"
    );

    post.stop();
    host.plays_on_after_record(&pre, &post, 3_000_000);

    // A Record that ends while the transport is stopped, and a next Record that starts before play
    // resumes: the Watch index still skips both Records' frames, so after them the TIME points name
    // their audio and the matched Δ returns to zero.
    host.cycle = true;
    host.position = 0;
    assert!(post.start_record_fixture(), "second Record");
    host.arm(&pre, &post, LOUD);
    for _ in 0..300 {
        host.play(&pre, &post, LOUD);
    }
    host.stopped(&pre, &post, 40);
    post.stop();
    let deadline = Instant::now() + CATCH_UP;
    while post.is_recording() || pre.is_recording() {
        assert!(Instant::now() < deadline, "the stopped Record closes");
        host.stopped(&pre, &post, 4);
    }
    host.stopped(&pre, &post, 40);
    // The previous Record's writers may still be closing ("Another Record is active"): press again.
    let deadline = Instant::now() + CATCH_UP;
    while !post.start_record_fixture() {
        assert!(Instant::now() < deadline, "a Record started while stopped");
        host.stopped(&pre, &post, 4);
    }
    host.stopped(&pre, &post, 40);
    host.cycle = false;
    host.position = 5_000_000;
    host.arm(&pre, &post, LOUD);
    for _ in 0..200 {
        host.play(&pre, &post, LOUD);
    }
    post.stop();
    host.plays_on_after_record(&pre, &post, 7_000_000);
    drop(post);
    drop(pre);
    let mut output = Vec::new();
    collect(&paths.plugin_data_dir(), &mut output);
    for role in ["PRE", "POST"] {
        let members: Vec<_> = output.iter().filter(|v| v["role"] == role).collect();
        assert!(members.len() >= 3, "{role} records of all three Records");
        let (mut most_wraps, mut longest) = (0, 0);
        for member in members {
            let typed: kirin_measure::plugin_data::PluginDataFile =
                serde_json::from_value(member.clone()).unwrap();
            assert!(kirin_measure::plugin_data::verify_checksum(&typed));
            let lufs_i = member["lufs_i"].as_f64().expect("Record I");
            assert!(
                lufs_i > -14.0,
                "{role} Record I covers every pass: {lufs_i}"
            );
            let (wraps, total) = explain_passes(role, member);
            most_wraps = most_wraps.max(wraps);
            longest = longest.max(total);
        }
        assert!(
            most_wraps >= 3,
            "{role} lists every LOOP wrap of the first Record"
        );
        assert!(
            longest >= record_frames,
            "{role} passes hold the Record: {longest} of {record_frames}"
        );
    }
}
