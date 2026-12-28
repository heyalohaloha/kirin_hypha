use super::*;

fn sample_wire(
    source: MeterSessionSnapshot,
    stamp: u64,
    context: Measurement,
    padding: bool,
) -> String {
    let mut cache = Cache::default();
    let t0 = Instant::now();
    let initial = MeterSession::new(48_000, ChannelLayout::stereo())
        .unwrap()
        .snapshot();
    let publication = MeterSessionPublication::new(initial);
    publication.publish_meter_feed(source, true);
    let cached = cache
        .read(&publication, observation(&publication), stamp, t0)
        .unwrap();
    let mut frame = frame(cached);
    frame.opened = None;
    frame.touched = None;
    frame.view = None;
    frame.measurement = Some(context);
    if context == Measurement::Track {
        frame.mix_display = None;
    }
    let plain = Writer::default()
        .append(BASE, OWNER, &frame, FACETS)
        .unwrap();
    if !padding {
        return plain;
    }
    let pad = "x".repeat(MAX_WATCH_BYTES - plain.len() + 64);
    let legacy = format!("{},\"pad\":\"{pad}\"}}", BASE.trim_end_matches('}'));
    Writer::default()
        .append(&legacy, OWNER, &frame, FACETS)
        .unwrap()
}

#[test]
fn watch_mix_display_emit_synthetic_samples() {
    let plain = fixture();
    let mut left = plain.clone();
    left.stereo.vu_dbfs[1] = None;
    left.stereo.balance_state = BalanceState::LeftOnly;
    left.stereo.balance_db = None;
    left.stereo.correlation = None;
    let mut preparing = plain.clone();
    preparing.summary = Default::default();
    preparing.max_lufs_m = None;
    preparing.plr = None;
    preparing.song_psr = None;
    preparing.stereo.clip_events.fill(0);
    preparing.stereo.field_observation_count = 0;
    preparing.stereo.mono_sum_db.fill(None);
    preparing.stereo.balance_state = BalanceState::Unavailable;
    preparing.stereo.balance_db = None;
    preparing.stereo.correlation = None;
    let cases = [
        (
            "level-space",
            sample_wire(plain.clone(), 1_000, Measurement::TwoMix, false),
        ),
        (
            "left-only",
            sample_wire(left, 1_200, Measurement::TwoMix, false),
        ),
        (
            "preparing",
            sample_wire(preparing, 1_400, Measurement::TwoMix, false),
        ),
        (
            "omitted",
            sample_wire(plain.clone(), 1_600, Measurement::TwoMix, true),
        ),
        (
            "track",
            sample_wire(plain, 1_800, Measurement::Track, false),
        ),
    ];
    for (name, wire) in cases {
        let decoded = decode(wire.clone());
        assert!(wire.len() <= MAX_WATCH_BYTES);
        let should_show = !matches!(name, "omitted" | "track");
        assert_eq!(decoded.get("mix_display").is_some(), should_show);
        if name == "omitted" {
            assert_eq!(decoded["link"]["omitted"], json!(["mix_display"]));
        }
        println!("MIX_DISPLAY_SAMPLE {name} {wire}");
    }
}

#[test]
#[ignore = "explicit isolated synthetic writer timing; never a release timing assertion"]
fn watch_mix_display_cpu_benchmark() {
    fn statistics(mut durations: Vec<Duration>) -> (f64, f64) {
        durations.sort_unstable();
        let n = durations.len();
        let us = |duration: Duration| duration.as_secs_f64() * 1_000_000.0;
        (
            (us(durations[(n - 1) / 2]) + us(durations[n / 2])) * 0.5,
            us(durations[(99 * n).div_ceil(100) - 1]),
        )
    }

    let (source, mut sample) = publication();
    let start = Instant::now();
    let sandbox = tempfile::tempdir().unwrap();
    let old_file = sandbox.path().join("before.json");
    let new_file = sandbox.path().join("after.json");
    let mut old = Writer::default();
    let mut new = Writer::default();
    let mut cache = Cache::default();
    let mut memory_before = Vec::new();
    let mut memory_after = Vec::new();
    let mut atomic_before = Vec::new();
    let mut atomic_after = Vec::new();
    const WARM: u32 = 128;
    const MEMORY: u32 = 2048;
    const ATOMIC: u32 = 120;
    for i in 0..WARM + MEMORY + ATOMIC {
        let stamp = 1_000 + u64::from(i) * 50;
        let synthetic_clock = start + Duration::from_millis(u64::from(i) * 50);
        let disk = i >= WARM + MEMORY;
        if i % 2 == 0 {
            sample.active_frames += 4_800;
            sample.observed_frames += 4_800;
            sample.summary.lufs_i = Some(-16.0 - f64::from(i % 20) * 0.01);
            source.publish_meter_feed(sample.clone(), true);
        }
        let mut measure = |mix: bool| {
            let start = Instant::now();
            let observed = observation(&source);
            let cached = if mix {
                cache.read(&source, observed, stamp, synthetic_clock)
            } else {
                None
            };
            let frame = Frame {
                playback_passes: None,
                mix_display: cached,
                name: None,
                measurement: Some(Measurement::TwoMix),
                channels: 2,
                sampled_at_ms: Some(stamp),
                levels: Some(&observed.levels),
                facts: Default::default(),
                opened: None,
                touched: None,
                view: None,
                blind: false,
            };
            let (writer, registry, file) = if mix {
                (&mut new, FACETS, &new_file)
            } else {
                (&mut old, &FACETS[..FACETS.len() - 1], &old_file)
            };
            let wire = writer.append(BASE, OWNER, &frame, registry).unwrap();
            if disk {
                crate::atomic_file::write_bytes_atomic(file, wire.as_bytes()).unwrap();
            } else {
                std::hint::black_box(&wire);
            }
            let elapsed = start.elapsed();
            assert_eq!(wire.contains("\"mix_display\":{"), mix);
            elapsed
        };
        // Alternate order; no asymmetric warm-up/cache order and no live data.
        let (before, after) = if i % 2 == 0 {
            (measure(false), measure(true))
        } else {
            let after = measure(true);
            (measure(false), after)
        };
        if disk {
            atomic_before.push(before);
            atomic_after.push(after);
        } else if i >= WARM {
            memory_before.push(before);
            memory_after.push(after);
        }
    }
    for (scope, before, after) in [
        ("serialize", memory_before, memory_after),
        ("atomic_file", atomic_before, atomic_after),
    ] {
        let n = before.len();
        let (before_median, before_p99) = statistics(before);
        let (after_median, after_p99) = statistics(after);
        println!("MIX_DISPLAY_CPU {scope} {n} before_median_us={before_median:.3} before_p99_us={before_p99:.3} after_median_us={after_median:.3} after_p99_us={after_p99:.3}");
    }
}

#[test]
fn watch_mix_display_spectrum_wires_current_full_low_and_paired_view() {
    use crate::spectrum::{AnalysisViewMode, SpectrumScope};
    let (source, _) = publication();
    let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    let t0 = Instant::now();
    runtime.seed_watch_spectrum_for_test(t0);
    let mut writer = Writer::default();
    let mut cache = Cache::default();
    let tick = |cache: &mut Cache, writer: &mut Writer, ms| {
        let cached = cache
            .read_with_spectrum(
                &source,
                observation(&source),
                1_000 + ms,
                t0 + Duration::from_millis(ms),
                Some(&runtime),
            )
            .unwrap();
        writer.append(BASE, OWNER, &frame(cached), FACETS).unwrap()
    };
    let full = tick(&mut cache, &mut writer, 0);
    let full_json = decode(full.clone());
    let spec = &full_json["mix_display"]["spectrum"];
    assert_eq!(spec["scope"], "full");
    assert_eq!(spec["mode"], "lr");
    assert_eq!(spec["band_count"], 256);
    assert!(spec.get("bands_side").is_none());
    // 種の先頭 6 帯は -144・-120・-119.999・-119.5・7.5・10 dB。10 dB は 0.5 dB 刻みの上限
    // 7.5 を超えるので、刻みは (10+120)/255 を 0.01 へ切り上げた 0.51 になる（N1800）。
    // byte は 0・0・1・1（0.5/0.51）・250（127.5/0.51）・255（130/0.51）。
    assert!(spec["bands"].as_str().unwrap().starts_with("AAABAfr/"));
    assert_eq!(spec["bands"].as_str().unwrap().len(), 344);
    assert_eq!(spec["step_db"].as_f64().unwrap() as f32, 0.51);
    assert_eq!(spec["floor_db"], -120.0);
    assert_eq!(tick(&mut cache, &mut writer, 50), full);
    runtime.while_watch_spectrum_busy_for_test(|| {
        let null = decode(tick(&mut cache, &mut writer, 51));
        assert!(null["mix_display"]["spectrum"].is_null());
        assert_eq!(
            null["mix_display"]["space"],
            full_json["mix_display"]["space"]
        );
        assert!(null["mix_display"]["seq"].as_u64() > full_json["mix_display"]["seq"].as_u64());
    });
    assert!(decode(tick(&mut cache, &mut writer, 100))["mix_display"]["spectrum"].is_null());
    assert!(runtime.set_spectrum_scope(SpectrumScope::Low));
    runtime.seed_watch_spectrum_for_test(t0 + Duration::from_millis(200));
    let low = tick(&mut cache, &mut writer, 200);
    assert_eq!(
        decode(low.clone())["mix_display"]["spectrum"]["scope"],
        "low"
    );
    assert!(runtime.set_mid_side_enabled(true));
    assert!(decode(tick(&mut cache, &mut writer, 250))["mix_display"]["spectrum"].is_null());
    runtime.seed_watch_spectrum_for_test(t0 + Duration::from_millis(400));
    let paired = tick(&mut cache, &mut writer, 400);
    let pair_json = decode(paired.clone());
    let spec = &pair_json["mix_display"]["spectrum"];
    assert_eq!(spec["scope"], "low");
    assert_eq!(spec["mode"], "mid_side");
    assert_eq!(spec["max_hz"], 300.0);
    assert_eq!(spec["bands_side"].as_str().unwrap().len(), 344);
    assert_ne!(spec["bands_side"], spec["bands"]);
    assert!(runtime.set_analysis_mode(AnalysisViewMode::Perceptual));
    assert!(decode(tick(&mut cache, &mut writer, 450))["mix_display"]["spectrum"].is_null());
    for (name, wire) in [
        ("freq-full", full),
        ("freq-low", low),
        ("freq-mid-side", paired),
    ] {
        let json = decode(wire.clone());
        assert!(serde_json::to_string(&json["mix_display"]).unwrap().len() <= 3_072);
        assert!(wire.len() <= MAX_WATCH_BYTES);
        println!("MIX_DISPLAY_SAMPLE {name} {wire}");
    }
}
