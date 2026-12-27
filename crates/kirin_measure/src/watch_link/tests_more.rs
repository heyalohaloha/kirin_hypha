#[test]
fn watch_link_synthetic_sixty_four_sources_processing_time() {
    let mut writers: Vec<_> = (0..64).map(|_| Writer::default()).collect();
    let mut f = frame();
    f.name = Some("Synthetic Vox/Dbl");
    let start = Instant::now();
    let mut total = 0;
    for tick in 0..10 {
        f.sampled_at_ms = Some(1_200 + tick * 100);
        for writer in &mut writers {
            total += std::hint::black_box(writer.append(BASE, OWNER, &f, FACETS).unwrap()).len();
        }
    }
    // Timing only: not a threshold, audio callback cost, IO probe, or external measured benchmark.
    eprintln!(
        "Watch display current synthetic 64x10 frames ({} bytes): {:?}",
        total,
        start.elapsed()
    );
}

#[cfg(target_os = "macos")]
#[test]
fn watch_product_opt_in_binds_atomic_ack_to_exact_tempfile_readback() {
    use std::{fs, os::unix::fs::PermissionsExt};
    let temp = tempfile::tempdir().unwrap();
    let watch_path = temp.path().join("synthetic-watch.json");
    let request_path = temp.path().join("link_request.fixture_instance.json");
    let applied_id = "00000000-0000-4000-8000-000000000101";
    let now = unix_ms(SystemTime::now()).unwrap();
    let opened = now - 5000;
    let legacy = json!({"v":2,"instance_id":"fixture_instance","daw_session_id":"fixture_session",
        "host_process_id":crate::current_host_process_id(),"watch_owner_id":OWNER})
    .to_string();
    let metadata = Arc::new(WatchMetadata::default());
    let display = LocalWatchDisplay::new(None, Arc::clone(&metadata), 2);
    let level = WatchView::from_codes(1, 1, 1, 0).unwrap();
    let time = WatchView::from_codes(2, 3, 1, 1).unwrap();
    metadata
        .reverse
        .lock()
        .unwrap()
        .bind_window_at(11, opened, || {
            Some(super::request::Clock {
                wall_ms: opened,
                mono_ms: 0,
            })
        });
    metadata.set_link_window(Some(opened), None, Some(level), Cause::Host, false);
    let run = || {
        serde_json::from_str::<Value>(&display.extend(
            legacy.clone(),
            SignalState::Inactive,
            &watch_path,
            OWNER,
        ))
        .unwrap()
    };
    let time_page =
        json!({"domain":"time","page":"history","target":"absolute","time_range":"30s"});
    let submit = |id: &str, page: &Value| {
        fs::write(
            &request_path,
            json!({"version":1,"request_id":id,"kind":"view/1",
            "target":{"instance_id":"fixture_instance","daw_session_id":"fixture_session",
                "host_process_id":crate::current_host_process_id(),"watch_owner_id":OWNER},
            "issuer":{"product":"kirin-os","device":"synthetic","epoch":"test"},
            "issued_at_ms":unix_ms(SystemTime::now()).unwrap(),"ttl_ms":3000,"view":page})
            .to_string(),
        )
        .unwrap();
        fs::set_permissions(&request_path, fs::Permissions::from_mode(0o600)).unwrap();
    };
    submit(applied_id, &time_page);
    assert_eq!(run()["link"]["accepts"], json!([]));
    assert!(metadata.take_reverse_request(11, false).is_none());
    assert_eq!(metadata.request_probe_count.load(Ordering::Relaxed), 0);

    // Bind the positive control to the engine's clock origin, even in the full suite.
    let active = metadata
        .reverse
        .lock()
        .unwrap()
        .transition_opt_in(true, super::reverse::fixture_activation_clock);
    assert!(active);
    metadata.reverse_enabled.store(active, Ordering::Release);
    super::permission::assert_denied_control_states(&metadata, || {
        run()["link"]["accepts"] == json!([])
    });
    submit(applied_id, &time_page);
    assert_eq!(run()["link"]["accepts"], json!(["view/1"]));
    super::permission::assert_one_reader_entry(&metadata);
    assert!(metadata.take_reverse_request(12, false).is_none());
    let request = metadata.take_reverse_request(11, false).unwrap();
    assert_eq!(request.coordinates, [2, 3, 1, 1]);
    assert!(!metadata.finish_reverse_request(12, request.ticket, opened, now, time, false));
    assert!(!metadata.finish_reverse_request(11, request.ticket, opened, now, level, false));
    assert_eq!(run()["link"]["ack"], json!([]));
    assert!(!metadata.finish_reverse_request(11, request.ticket, opened, now, time, false));
    assert!(metadata.finish_reverse_request(11, request.ticket, opened, 0, time, false));
    metadata.set_link_window(Some(opened), None, Some(time), Cause::Host, false);
    let wire = run();
    assert_eq!(wire["view"]["cause"], format!("request:{applied_id}"));
    assert_eq!(
        wire["link"]["ack"],
        json!([{"request_id":applied_id,"code":"applied","seq":wire["view"]["seq"]}])
    );
    assert!(!metadata.finish_reverse_request(11, request.ticket, opened, now, time, false));
    assert!(wire["focus"]["touched_at_ms"].is_null());
    // Recording is a concrete editor/engine guard, not part of the IO snapshot.
    let record_id = "00000000-0000-4000-8000-000000000209";
    submit(record_id, &time_page);
    let pending = run();
    assert!(
        pending["link"]["ack"]
            .as_array()
            .unwrap()
            .iter()
            .all(|ack| ack["request_id"] != record_id),
        "same view must wait for the editor/engine record guard"
    );
    assert!(metadata.take_reverse_request(11, true).is_none());
    let denied = run();
    assert!(denied["link"]["ack"]
        .as_array()
        .unwrap()
        .iter()
        .any(|ack| ack["request_id"] == record_id && ack["code"] == "busy_keep"));
    assert_eq!(
        denied["view"], wire["view"],
        "Record keeps the existing view"
    );
    for index in 201..206 {
        let id = format!("00000000-0000-4000-8000-{index:012}");
        submit(&id, &time_page);
        run();
        let current = metadata.take_reverse_request(11, false).unwrap();
        assert_eq!(current.coordinates, [2, 3, 1, 1]);
        assert!(metadata.reject_reverse_request(11, current.ticket, 0, false));
        let same = run();
        let acks = same["link"]["ack"].as_array().unwrap();
        assert!(acks.len() <= 4, "wire receipt bound remains four");
        assert_eq!(
            same["view"], wire["view"],
            "same page {index} retains the current applied view"
        );
        assert!(
            acks.iter()
                .any(|ack| ack
                    == &json!({"request_id":id,"code":"applied","seq":wire["view"]["seq"]}))
        );
        assert!(metadata.take_reverse_request(11, false).is_none());
    }
    let changed_id = "00000000-0000-4000-8000-000000000206";
    submit(
        changed_id,
        &json!({"domain":"level","page":"summary","target":"absolute","time_range":null}),
    );
    run();
    let change = metadata.take_reverse_request(11, false).unwrap();
    assert!(metadata.finish_reverse_request(11, change.ticket, opened, 0, level, false));
    let changed = run();
    assert_eq!(changed["view"]["cause"], format!("request:{changed_id}"));
    let acks = changed["link"]["ack"].as_array().unwrap();
    assert_eq!(acks.len(), 4);
    assert!(acks
        .iter()
        .any(|ack| ack["request_id"] == changed_id && ack["code"] == "applied"));
    assert!(
        !acks.iter().any(|ack| ack["request_id"] == applied_id),
        "previous origin becomes eligible for normal eviction"
    );
    metadata.bind_reverse_window(12, opened);
    assert!(run().get("view").is_none());
    metadata.set_link_window(Some(opened), Some(now), Some(level), Cause::User, false);
    assert_eq!(run()["view"]["cause"], "user");
    metadata.set_reverse_accepts(false);
    let off = run();
    assert_eq!(off["link"]["accepts"], json!([]));
    assert_eq!(off["link"]["ack"], json!([]));
}

#[path = "facet_tests.rs"]
mod facets;

#[test]
fn p31_five_one_roles_nulls_and_legacy_compatibility() {
    use crate::channel_layout::ChannelRole::*;
    use crate::meter_session::WatchSurround51;
    let ordered = [RightSurround, Lfe, Left, Centre, LeftSurround, Right];
    let data = WatchSurround51::from_roles(
        &ordered,
        &[
            Some(-6.0),
            Some(-4.0),
            Some(-1.0),
            None,
            Some(f64::NAN),
            Some(-2.0),
        ],
        &[6, 4, 1, 3, 5, 2],
        true,
        Some(-23.0),
        None,
    )
    .unwrap();
    assert!(WatchSurround51::from_roles(&[], &[], &[], false, None, None).is_none());
    assert!(WatchSurround51::from_roles(&ordered[..5], &[], &[], false, None, None).is_none());
    assert!(WatchSurround51::from_roles(
        &[Right, Lfe, Left, Centre, LeftSurround, Right],
        &[],
        &[],
        false,
        None,
        None
    )
    .is_none());
    let mut f = frame();
    f.facts.surround_5_1 = Some(data);
    assert!(
        read(&Writer::default().append(BASE, OWNER, &f, FACETS).unwrap())["meter_display"]
            .get("surround_5_1")
            .is_none()
    );
    f.channels = 1;
    assert!(
        read(&Writer::default().append(BASE, OWNER, &f, FACETS).unwrap())["meter_display"]
            .get("surround_5_1")
            .is_none()
    );
    f.channels = 6;
    f.levels = Some(&[Some(-20.0); 6]);
    let wire = read(&Writer::default().append(BASE, OWNER, &f, FACETS).unwrap());
    let ext = &wire["meter_display"]["surround_5_1"];
    assert_eq!(ext["layout"], "5.1");
    assert_eq!(
        ext["channels"]
            .as_array()
            .unwrap()
            .iter()
            .map(|c| c["role"].as_str().unwrap())
            .collect::<Vec<_>>(),
        ["L", "R", "C", "LFE", "Ls", "Rs"]
    );
    assert_eq!(ext["channels"][0]["sample_peak_dbfs"], -1.0);
    assert_eq!(ext["channels"][3]["sample_peak_dbfs"], -4.0);
    assert_eq!(ext["channels"][3]["clip_events"], 4);
    assert!(ext["channels"][2]["sample_peak_dbfs"].is_null());
    assert!(ext["channels"][4]["sample_peak_dbfs"].is_null());
    assert_eq!(ext["program"]["lfe_included_in_loudness"], false);
    assert_eq!(ext["program"]["lufs_m"], -23.0);
    assert!(ext["program"]["lufs_s"].is_null());
    f.sampled_at_ms = None;
    assert!(
        read(&Writer::default().append(BASE, OWNER, &f, FACETS).unwrap())["meter_display"]
            .get("surround_5_1")
            .is_none()
    );
}

#[test]
fn p31_budget_drops_only_the_new_extension() {
    use crate::channel_layout::{ChannelLayout, LayoutId};
    use crate::meter_session::WatchSurround51;
    let layout = ChannelLayout::by_id(LayoutId::Surround5_1);
    let mut f = frame();
    f.channels = 6;
    f.levels = Some(&[Some(-20.0); 6]);
    let plain = Writer::default().append(BASE, OWNER, &f, FACETS).unwrap();
    let padded = format!(
        "{{\"v\":2,\"role\":\"POST\",\"crest\":2.300,\"pad\":\"{}\"}}",
        "x".repeat(MAX_WATCH_BYTES - plain.len() - 12)
    );
    let expected = Writer::default()
        .append(&padded, OWNER, &f, FACETS)
        .unwrap();
    assert!(read(&expected).get("meter_display").is_some());
    f.facts.surround_5_1 =
        WatchSurround51::from_roles(layout.roles(), &[Some(-20.0); 6], &[0; 6], true, None, None);
    assert_eq!(
        Writer::default()
            .append(&padded, OWNER, &f, FACETS)
            .unwrap(),
        expected
    );
}

#[test]
fn p31_lfe_only_keeps_channel_peak_without_program_loudness() {
    use crate::channel_layout::{ChannelLayout, LayoutId};
    use crate::meter_session::{MeterSession, MeterSessionPublication, WatchRead};
    let layout = ChannelLayout::by_id(LayoutId::Surround5_1);
    let mut session = MeterSession::new(48_000, layout).unwrap();
    let publication = MeterSessionPublication::new(session.snapshot());
    for chunk in 0..10 {
        let samples: Vec<_> = (0..4_800)
            .flat_map(|i| {
                let peak = 0.6
                    * (2.0 * std::f64::consts::PI * 120.0 * (chunk * 4800 + i) as f64 / 48_000.0)
                        .sin();
                [0.0, 0.0, 0.0, peak, 0.0, 0.0]
            })
            .collect();
        assert!(session.push_active(&samples));
        publication.publish_meter_feed(session.snapshot(), true);
    }
    let WatchRead::Known(sample) = publication.try_watch_observation() else {
        panic!("validated observation missing")
    };
    let ext = sample.facts.surround_5_1.unwrap();
    assert!(ext.peak_dbfs[3].is_some());
    assert!(
        ext.lufs_m.is_none(),
        "LFE must not contribute to program loudness"
    );
    assert!(ext.lufs_s.is_none());
}

#[test]
fn a_loop_keeps_the_same_level_values_the_level_page_shows() {
    use crate::channel_layout::ChannelLayout;
    use crate::meter_session::{MeterSession, MeterSessionPublication, WatchRead};
    use crate::{CaptureClockSource, MeterClockStart};
    let (step, lap) = (4_800_usize, 80_usize); // 100 ms, an 8 s loop
    let sound = |k: usize| -> Vec<f64> {
        (0..step)
            .flat_map(|i| {
                let n = (k * step + i) as f64;
                let level = 0.05 + 0.4 * (k % lap) as f64 / lap as f64;
                [level * (std::f64::consts::TAU * 997.0 * n / 48_000.0).sin(); 2]
            })
            .collect()
    };
    let mut looped = MeterSession::new(48_000, ChannelLayout::stereo()).unwrap();
    let mut straight = MeterSession::new(48_000, ChannelLayout::stereo()).unwrap();
    let publication = MeterSessionPublication::new(looped.snapshot());
    let mut clock = meter_display::WatchMeterClock::default();
    let mut s_seen = false;
    for k in 0..lap * 3 {
        let block = sound(k);
        let at = MeterClockStart {
            position_samples: Some(((k % lap) * step) as i64),
            epoch: Some(1 + (k / lap) as u64),
            source: CaptureClockSource::ProjectTimeline,
            ..Default::default()
        };
        assert!(looped.push_active_at(&block, at));
        assert!(straight.push_active(&block));
        publication.publish_meter_feed(looped.snapshot(), true);
        let seen = publication.try_watch_observation();
        assert!(k < 3 || matches!(seen, WatchRead::Known(_)), "{k}");
        let Some((levels, stamp)) = clock.read(seen, Instant::now(), SystemTime::now()) else {
            assert!(k < 3, "{k}: the meter left the packet");
            continue;
        };
        let mut f = frame();
        f.sampled_at_ms = Some(stamp);
        f.levels = Some(&levels);
        f.facts = clock.facts();
        let wire = read(&Writer::default().append(BASE, OWNER, &f, FACETS).unwrap());
        let now = &wire["meter_display"]["program"];
        assert_eq!(now["v"], 1);
        let truth = straight.snapshot().current;
        for (name, expected) in [
            ("lufs_m", truth.lufs_m),
            ("lufs_s", truth.lufs_s),
            ("true_peak", truth.true_peak),
            ("crest", truth.crest),
            ("psr", truth.psr),
        ] {
            let got = now[name].as_f64();
            assert_eq!(got.is_some(), expected.is_some(), "{k} {name}");
            if let (Some(got), Some(expected)) = (got, expected) {
                assert!(
                    (got - expected).abs() <= 0.000_6,
                    "{k} {name}: {got} {expected}"
                );
            }
        }
        let s_now = now["lufs_s"].is_number();
        assert!(s_now || !s_seen, "{k}: S went away after a loop");
        s_seen |= s_now;
        f.blind = true;
        let hidden = read(&Writer::default().append(BASE, OWNER, &f, FACETS).unwrap());
        assert!(hidden["meter_display"].get("program").is_none());
    }
    assert!(s_seen);
    let mut f = frame();
    f.facts = clock.facts();
    f.sampled_at_ms = None;
    let stopped = read(&Writer::default().append(BASE, OWNER, &f, FACETS).unwrap());
    assert!(stopped["meter_display"].get("program").is_none());
}
