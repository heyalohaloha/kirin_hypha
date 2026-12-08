#[test]
fn watch_track_freq_retires_at_250ms_and_while_spectrum_is_being_written() {
    for busy in [false, true] {
        let (source, _) = publication();
        let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
        let t0 = Instant::now();
        let mut cache = Cache::default();
        let mut writer = Writer::default();
        runtime.seed_watch_spectrum_for_test(t0);
        let mut tick = |ms| {
            let cached = cache
                .read_track_spectrum(
                    &source,
                    observation(&source),
                    1000 + ms,
                    t0 + Duration::from_millis(ms),
                    &runtime,
                )
                .unwrap();
            let frame = Frame {
                measurement: Some(Measurement::Track),
                ..frame(cached)
            };
            decode(writer.append(BASE, OWNER, &frame, FACETS).unwrap())
        };
        let first = tick(0);
        assert!(first["mix_display"]["spectrum"]["bands"].is_string());
        let next = if busy {
            let mut locked_row = None;
            runtime.while_watch_spectrum_busy_for_test(|| {
                locked_row = Some(tick(50));
            });
            locked_row.expect("locked Watch snapshot was taken")
        } else {
            assert!(tick(249)["mix_display"]["spectrum"]["bands"].is_string());
            tick(250)
        };
        assert!(next["mix_display"]["spectrum"].is_null());
        assert_eq!(next["mix_display"].as_object().unwrap().len(), 4);
        let seq = next["mix_display"]["seq"].as_u64().unwrap();
        assert!(seq > first["mix_display"]["seq"].as_u64().unwrap());
        assert!(seq <= next["link"]["seq"].as_u64().unwrap());
    }
}

#[test]
fn watcher_owner_restart_requires_a_fresh_measurement_before_republishing_numbers() {
    let (source, mut fresh) = publication();
    let metadata = Arc::new(WatchMetadata::default());
    metadata.set_measurement(Some(Measurement::TwoMix));
    let display = LocalWatchDisplay::new(Some(Arc::clone(&source)), metadata, 2);
    let run = |owner: &str| {
        decode(display.extend_post(
            BASE.into(),
            SignalState::Active,
            Path::new("synthetic/watch-owner"),
            owner,
        ))
    };
    let first = run(OWNER);
    assert!(first.get("mix_display").is_some());
    assert!(first["meter_display"]["sampled_at_ms"].is_u64());
    let restarted = run("new-fixture-owner");
    assert!(
        restarted.get("mix_display").is_none(),
        "owner must not republish a former 2MIX snapshot"
    );
    assert!(
        restarted["meter_display"]["sampled_at_ms"].is_null(),
        "owner must not restamp a former Watch sample"
    );
    assert!(
        run("new-fixture-owner").get("mix_display").is_none(),
        "a repeated old snapshot is not proof of fresh audio"
    );
    fresh.observed_frames += 4_800;
    fresh.active_frames += 4_800;
    fresh.summary.lufs_i = Some(-24.0);
    source.publish_meter_feed(fresh, true);
    let new = run("new-fixture-owner");
    assert_eq!(new["mix_display"]["level"]["lufs_i"], -24.0);
    assert!(new["meter_display"]["sampled_at_ms"].is_u64());
}

#[test]
fn unchanged_watch_mix_returns_with_the_same_sequence_after_budget_omission() {
    let (source, _) = publication();
    let mut cache = Cache::default();
    let now = Instant::now();
    let data = cache
        .read(&source, observation(&source), 1000, now)
        .unwrap();
    let mut writer = Writer::default();
    let one = writer.append(BASE, OWNER, &frame(data), FACETS).unwrap();
    let first = decode(one.clone());
    let pad = "x".repeat(MAX_WATCH_BYTES - one.len() + 64);
    let padded = format!("{},\"pad\":\"{pad}\"}}", BASE.trim_end_matches('}'));
    let omitted = decode(writer.append(&padded, OWNER, &frame(data), FACETS).unwrap());
    assert!(omitted.get("mix_display").is_none());
    assert_eq!(omitted["link"]["omitted"], json!(["mix_display"]));
    let restored = decode(writer.append(BASE, OWNER, &frame(data), FACETS).unwrap());
    assert_eq!(restored["link"]["seq"], first["link"]["seq"]);
    assert_eq!(restored["mix_display"], first["mix_display"]);
}

#[test]
fn unchanged_watch_track_freq_returns_with_same_sequence_after_budget_omission() {
    let (source, _) = publication();
    let now = Instant::now();
    let spectrum = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    spectrum.seed_watch_spectrum_for_test(now);
    let mut cache = Cache::default();
    let data = cache
        .read_track_spectrum(&source, observation(&source), 1000, now, &spectrum)
        .unwrap();
    let stable = Frame {
        measurement: Some(Measurement::Track),
        ..frame(data)
    };
    let mut writer = Writer::default();
    let one = writer.append(BASE, OWNER, &stable, FACETS).unwrap();
    let first = decode(one.clone());
    assert_eq!(first["context"]["measurement"], "track");
    assert!(first["mix_display"]["spectrum"]["bands"].is_string());
    assert!(first["mix_display"].get("level").is_none());
    assert!(first["mix_display"].get("space").is_none());

    let pad = "x".repeat(MAX_WATCH_BYTES - one.len() + 64);
    let padded = format!("{},\"pad\":\"{pad}\"}}", BASE.trim_end_matches('}'));
    let omitted = decode(writer.append(&padded, OWNER, &stable, FACETS).unwrap());
    assert!(omitted.get("mix_display").is_none());
    assert_eq!(omitted["link"]["omitted"], json!(["mix_display"]));
    assert_eq!(omitted["link"]["seq"], first["link"]["seq"]);
    assert_eq!(omitted["context"]["measurement"], "track");

    let restored = decode(writer.append(BASE, OWNER, &stable, FACETS).unwrap());
    assert_eq!(restored["link"]["seq"], first["link"]["seq"]);
    assert_eq!(restored["mix_display"], first["mix_display"]);
    assert_eq!(restored["link"]["omitted"], json!([]));
}
