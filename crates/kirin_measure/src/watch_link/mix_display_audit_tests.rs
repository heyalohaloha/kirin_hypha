use super::*;

#[test]
fn watch_mix_display_spectrum_ages_the_cached_bands_not_the_newest_proof() {
    for check_lag in [false, true] {
        let (source, _) = publication();
        let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
        let t0 = Instant::now();
        let old_at = if check_lag {
            t0
        } else {
            t0 - Duration::from_millis(180)
        };
        let (last_good_ms, expire_ms) = if check_lag { (25, 26) } else { (69, 70) };
        runtime.seed_watch_spectrum_frame_for_test(old_at, 48_000, -70.0);
        let mut writer = Writer::default();
        let mut cache = Cache::default();
        let tick = |cache: &mut Cache, writer: &mut Writer, ms| {
            let data = cache
                .read_with_spectrum(
                    &source,
                    observation(&source),
                    1_000 + ms,
                    t0 + Duration::from_millis(ms),
                    Some(&runtime),
                )
                .unwrap();
            decode(writer.append(BASE, OWNER, &frame(data), FACETS).unwrap())
        };
        let first = tick(&mut cache, &mut writer, 0);
        let old = &first["mix_display"];
        assert!(old["spectrum"]["bands"].is_string());

        // A fresh *different* frame, with unchanged stream/selection/clock.
        // Its input lag is zero; the cache's is exactly the accepted bound in the lag case.
        let newest_end = if check_lag { 60_000 } else { 49_000 };
        if check_lag {
            // History keeps a frame only within sample_rate / 20 (2_400 samples) of the
            // previous one; a single 48_000 -> 60_000 hop starts a second continuity segment
            // and the cached bands are then rightly rejected. Walk the same segment instead.
            for (ms, end) in [(5, 50_400), (10, 52_800), (15, 55_200), (20, 57_600)] {
                runtime.seed_watch_spectrum_frame_for_test(
                    t0 + Duration::from_millis(ms),
                    end,
                    -60.0,
                );
            }
        }
        runtime.seed_watch_spectrum_frame_for_test(
            t0 + Duration::from_millis(last_good_ms),
            newest_end,
            -60.0,
        );
        assert_eq!(
            tick(&mut cache, &mut writer, last_good_ms)["mix_display"],
            *old
        );
        if check_lag {
            runtime.seed_watch_spectrum_frame_for_test(
                t0 + Duration::from_millis(expire_ms),
                newest_end + 1,
                -60.0,
            );
        }
        let at_expiry = t0 + Duration::from_millis(expire_ms);
        assert!(runtime.try_watch_spectrum(at_expiry, false).is_some());
        let retired = tick(&mut cache, &mut writer, expire_ms);
        let current = &retired["mix_display"];
        assert!(
            current["spectrum"].is_null(),
            "the producer's newer frame cannot lend freshness"
        );
        assert_eq!(old["level"], current["level"]);
        assert_eq!(old["space"], current["space"]);
        assert!(current["seq"].as_u64() > old["seq"].as_u64());
        assert_eq!(tick(&mut cache, &mut writer, 199)["mix_display"], *current);
        let rebuilt = tick(&mut cache, &mut writer, 200);
        let bands = &rebuilt["mix_display"]["spectrum"]["bands"];
        assert!(bands.is_string());
        assert_ne!(*bands, old["spectrum"]["bands"]);
    }
}

#[test]
fn watch_mix_display_actually_clipped_mono_has_no_lr_pair_but_stereo_has_counts() {
    for layout in [ChannelLayout::mono(), ChannelLayout::stereo()] {
        let channels = layout.channel_count();
        let mut meter = MeterSession::new(48_000, layout).unwrap();
        let source = MeterSessionPublication::new(meter.snapshot());
        let mut interleaved = vec![0.2; 14_400 * channels];
        for frame in [20, 900] {
            interleaved[frame * channels] = 1.1;
        }
        if channels == 2 {
            interleaved[1_234 * channels + 1] = 1.1;
        }
        assert!(meter.push_active(&interleaved));
        let snapshot = meter.snapshot();
        assert_eq!(
            snapshot.stereo.clip_events[0], 2,
            "actual measurement counts physical clips"
        );
        if channels == 1 {
            assert!(layout.index_of(ChannelRole::Centre).is_some());
            assert!(layout.index_of(ChannelRole::Left).is_none());
        }
        source.publish_meter_feed(snapshot, true);
        let mut writer = Writer::default();
        let mut cache = Cache::default();
        let data = cache
            .read(&source, observation(&source), 1_000, Instant::now())
            .unwrap();
        let shown = Frame {
            channels,
            ..frame(data)
        };
        let wire = writer.append(BASE, OWNER, &shown, FACETS).unwrap();
        let json = decode(wire.clone());
        let sample = &json["mix_display"];
        if channels == 1 {
            assert_eq!(sample["level"].get("clip_events"), Some(&Value::Null));
            assert!(sample["space"]["correlation"].is_null());
            assert!(sample["space"]["balance_db"].is_null());
            assert_eq!(sample["space"]["balance_state"], "unavailable");
            assert!(sample["space"]["field"].is_null());
            assert!(sample["space"]["mono_sum_db"]
                .as_array()
                .unwrap()
                .iter()
                .all(Value::is_null));
            println!("MIX_DISPLAY_SAMPLE mono-clipped {wire}");
        } else {
            assert_eq!(sample["level"]["clip_events"], json!([2, 1]));
        }
    }
}
