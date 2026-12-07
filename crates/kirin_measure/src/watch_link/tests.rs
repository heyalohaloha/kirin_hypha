use super::*;
use serde_json::{json, Value};

const BASE: &str = r#"{"v":2,"role":"POST","crest":2.300}"#;
const OWNER: &str = "40100102-1234-4abc-8def-123456789001";
const ALT_OWNER: &str = "40100102-1234-4abc-8def-123456789002";

fn read(wire: &str) -> Value {
    let (legacy, _) = wire.split_once(",\"link\":").unwrap();
    assert!(legacy.starts_with("{\"v\":2,"));
    serde_json::from_str(wire).unwrap()
}
fn frame<'a>() -> Frame<'a> {
    Frame {
        playback_passes: None,
        mix_display: None,
        name: None,
        measurement: None,
        channels: 2,
        sampled_at_ms: Some(1200),
        levels: Some(&[Some(-25.0), Some(-23.0)]),
        surround_5_1: None,
        opened: Some(1100),
        touched: Some(1150),
        view: WatchView::from_codes(2, 3, 1, 1).map(|v| (v, Cause::User)),
        blind: false,
    }
}

#[test]
fn watch_link_golden_samples_and_seq_per_exact_owner_not_clock() {
    let mut producer = Writer::default();
    let mut f = frame();
    let one = producer.append(BASE, OWNER, &f, FACETS).unwrap();
    assert_eq!(
        format!("{}}}", one.split_once(",\"link\":").unwrap().0),
        BASE
    );
    let one = read(&one);
    assert_eq!(one["link"]["seq"], 1);
    assert_eq!(one["view"]["cause"], "user");
    assert_eq!(one["focus"]["opened_at_ms"], one["editor_opened_at_ms"]);
    assert_eq!(one["link"]["accepts"], json!([]));
    assert_eq!(one["link"]["ack"], json!([]));
    f.sampled_at_ms = Some(1190);
    f.levels = Some(&[Some(-9.0), Some(-5.0)]);
    let meter_only = read(&producer.append(BASE, OWNER, &f, FACETS).unwrap());
    assert_eq!(meter_only["link"]["seq"], 1);
    assert_eq!(meter_only["meter_display"]["seq"], 1);
    assert_eq!(meter_only["meter_display"]["sampled_at_ms"], 1190);
    f.touched = Some(1090); // wall-clock backwards, still a new committed focus fact
    let focus = read(&producer.append(BASE, OWNER, &f, FACETS).unwrap());
    assert_eq!(focus["link"]["seq"], 2);
    assert_eq!(focus["focus"]["seq"], 2);
    assert_eq!(focus["view"]["seq"], 1);
    let replacement = read(&producer.append(BASE, ALT_OWNER, &f, FACETS).unwrap());
    assert_eq!(replacement["link"]["seq"], 1);
    assert_eq!(replacement["focus"]["seq"], 1);
}

#[test]
fn watch_link_lock_contention_keeps_complete_last_snapshot_ten_thousand_times() {
    let metadata = Arc::new(WatchMetadata::default());
    let display = LocalWatchDisplay::new(None, Arc::clone(&metadata), 2);
    let path = Path::new("synthetic/no-real-data.json");
    metadata.set_link_window(
        Some(100),
        Some(200),
        WatchView::from_codes(2, 3, 1, 1),
        Cause::User,
        false,
    );
    let run = || display.extend(BASE.to_owned(), SignalState::Inactive, path, OWNER);
    let before = run();
    {
        // A deliberate deterministic collision, not timing/probability or sleeping.
        let mut pending = metadata.inner.lock().unwrap();
        Arc::make_mut(&mut pending).opened = None;
        Arc::make_mut(&mut pending).view = None;
        for _ in 0..10_000 {
            assert_eq!(run(), before);
        }
    }
    let closed = read(&run());
    assert_eq!(closed["link"]["seq"], 2);
    assert!(closed.get("view").is_none());
    assert!(closed["focus"]["opened_at_ms"].is_null());
}

#[test]
fn watch_link_blind_hold_distinct_from_closed_and_retire_releases_shape() {
    let mut producer = Writer::default();
    let mut f = frame();
    let one = read(&producer.append(BASE, OWNER, &f, FACETS).unwrap());
    f.blind = true;
    let hold = read(&producer.append(BASE, OWNER, &f, FACETS).unwrap());
    assert_eq!(hold["link"]["hold"], "blind");
    assert_eq!(hold["link"]["omitted"], json!([]));
    assert!(hold.get("view").is_none());
    assert_eq!(hold["focus"]["opened_at_ms"], 1100);
    assert_eq!(hold["meter_display"], one["meter_display"]);
    f.blind = false;
    f.view = WatchView::from_codes(1, 2, 1, 0).map(|v| (v, Cause::Restore));
    let returned = read(&producer.append(BASE, OWNER, &f, FACETS).unwrap());
    assert!(returned["link"]["hold"].is_null());
    assert_eq!(returned["view"]["seq"], 3);
    assert_eq!(returned["view"]["cause"], "restore");
    f.opened = None;
    f.touched = None;
    f.view = None;
    let closed = read(&producer.append(BASE, OWNER, &f, FACETS).unwrap());
    assert!(closed["link"]["hold"].is_null());
    assert!(closed.get("view").is_none());
    assert!(closed["editor_opened_at_ms"].is_null());
}

#[test]
fn watch_link_blind_barrier_redacts_view_even_with_a_contended_copy() {
    let metadata = Arc::new(WatchMetadata::default());
    let display = LocalWatchDisplay::new(None, Arc::clone(&metadata), 2);
    let path = Path::new("synthetic/no-real-data.json");
    metadata.set_link_window(
        Some(10),
        None,
        WatchView::from_codes(2, 3, 1, 1),
        Cause::User,
        false,
    );
    let run = || read(&display.extend(BASE.to_owned(), SignalState::Inactive, path, OWNER));
    assert_eq!(run()["view"]["domain"], "time");
    let lock = metadata.inner.lock().unwrap();
    metadata.blind_barrier.store(true, Ordering::Release);
    let held = run();
    assert_eq!(held["link"]["hold"], "blind");
    assert!(held.get("view").is_none());
    assert_eq!(held["focus"]["opened_at_ms"], 10);
    drop(lock);
    metadata.set_link_window(
        Some(10),
        Some(20),
        WatchView::from_codes(3, 8, 1, 0),
        Cause::User,
        false,
    );
    let released = run();
    assert_eq!(released["view"]["domain"], "frequency");
    assert!(released["link"]["hold"].is_null());
}

#[test]
fn watch_link_budget_drops_lowest_priority_without_changing_legacy() {
    let f = frame();
    let small = Writer::default().append(BASE, OWNER, &f, FACETS).unwrap();
    assert!(small.len() < 2048);
    let pad = MAX_WATCH_BYTES - small.len();
    let base = BASE.replace("2.300", &format!("\"{}\"", "x".repeat(pad + 4)));
    let trimmed = Writer::default().append(&base, OWNER, &f, FACETS).unwrap();
    assert!(trimmed.len() <= MAX_WATCH_BYTES);
    let trimmed = read(&trimmed);
    assert_eq!(trimmed["link"]["omitted"], json!(["focus"]));
    assert!(trimmed.get("focus").is_none());
    assert_eq!(trimmed["view"]["version"], 1);
    assert!(trimmed["editor_opened_at_ms"].is_u64());
}

#[test]
fn watch_link_one_registration_isolated_unknown_and_broken_producers() {
    let mut registrations = FACETS.to_vec();
    registrations.push(Registration {
        name: "future",
        cap: "future/9",
        max: 9,
        hidden: |_| false,
        build: |_| {
            Facet::new(
                true,
                FacetBody::Synthetic(json!({"version":9,"data":"too long"})),
            )
        },
    });
    registrations.push(Registration {
        name: "broken",
        cap: "broken/1",
        max: 256,
        hidden: |_| false,
        build: |_| None,
    });
    let mut writer = Writer::default();
    let base = read(
        &Writer::default()
            .append(BASE, OWNER, &frame(), FACETS)
            .unwrap(),
    );
    let next = read(
        &writer
            .append(BASE, OWNER, &frame(), &registrations)
            .unwrap(),
    );
    assert_eq!(next["link"]["omitted"], json!(["future"]));
    assert!(next.get("future").is_none());
    assert!(next.get("broken").is_none());
    for k in ["meter_display", "view", "focus", "editor_opened_at_ms"] {
        assert_eq!(base[k], next[k]);
    }
}

#[test]
fn watch_link_offline_view_never_reopens_a_closed_or_retargeted_window() {
    let mut writer = Writer::default();
    let mut f = frame();
    writer.append(BASE, OWNER, &f, FACETS).unwrap();
    assert_eq!(
        writer.retained_offline_view(OWNER, f.opened, f.touched, f.view),
        f.view
    );
    assert_eq!(
        writer.retained_offline_view(ALT_OWNER, f.opened, f.touched, f.view),
        None
    );
    assert_eq!(
        writer.retained_offline_view(OWNER, f.opened, Some(1160), f.view),
        None
    );
    assert_eq!(
        writer.retained_offline_view(OWNER, f.opened, f.touched, None),
        None
    );
    f.opened = None;
    f.touched = None;
    f.view = writer.retained_offline_view(OWNER, f.opened, f.touched, None);
    let closed = read(&writer.append(BASE, OWNER, &f, FACETS).unwrap());
    assert!(closed.get("view").is_none());
    assert!(closed["focus"]["opened_at_ms"].is_null());
    assert!(closed["link"]["hold"].is_null());
}

fn padded_legacy(bytes: usize) -> String {
    const WRAP: usize = r#"{"v":2,"role":"POST","pad":""}"#.len();
    format!(
        r#"{{"v":2,"role":"POST","pad":"{}"}}"#,
        "x".repeat(bytes - WRAP)
    )
}

#[test]
fn watch_link_required_hold_outlives_alias_and_budget_drops() {
    let mut f = frame();
    f.blind = true;
    let caps = FACETS.iter().map(|r| r.cap).collect();
    let omitted = ["focus", "meter_display"];
    let required = serde_json::to_string(&Link {
        version: 1,
        seq: 1,
        caps,
        accepts: &[],
        ack: &[],
        hold: Some("blind"),
        omitted: &omitted,
    })
    .unwrap();
    let base = padded_legacy(MAX_WATCH_BYTES - r#","link":"#.len() - required.len());
    let mut writer = Writer::default();
    let wire = writer
        .append(&base, OWNER, &f, FACETS)
        .expect("mandatory hold must fit without alias");
    assert_eq!(wire.len(), MAX_WATCH_BYTES);
    assert_eq!(
        format!("{}}}", wire.split_once(",\"link\":").unwrap().0),
        base
    );
    let parsed = read(&wire);
    assert_eq!(parsed["link"]["hold"], "blind");
    assert_eq!(parsed["link"]["omitted"], json!(omitted));
    assert!(parsed.get("editor_opened_at_ms").is_none());
    assert!(parsed.get("view").is_none());
    for legacy in [
        padded_legacy(MAX_WATCH_BYTES),
        padded_legacy(MAX_WATCH_BYTES + 1),
        base.replacen("xxxx", "ééx", 1),
    ] {
        assert!(Writer::default()
            .append(&legacy, OWNER, &f, FACETS)
            .is_none());
    }
}

#[test]
fn watch_link_each_visible_facet_builds_once_per_tick() {
    use std::sync::atomic::{AtomicUsize, Ordering};
    static BUILDS: AtomicUsize = AtomicUsize::new(0);
    let facets = [Registration {
        name: "counter",
        cap: "counter/1",
        max: 128,
        hidden: |_| false,
        build: |_| {
            BUILDS.fetch_add(1, Ordering::Relaxed);
            Facet::new(
                true,
                FacetBody::Synthetic(json!({"version":1,"unchanged":"0"})),
            )
        },
    }];
    let mut writer = Writer::default();
    for _ in 0..2 {
        let wire = read(&writer.append(BASE, OWNER, &frame(), &facets).unwrap());
        assert_eq!(wire["counter"]["seq"], 1);
        assert_eq!(wire["counter"]["unchanged"], "0");
    }
    assert_eq!(BUILDS.load(Ordering::Relaxed), 2);
}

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
    f.surround_5_1 = Some(data);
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
    f.surround_5_1 =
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
    let ext = sample.surround_5_1.unwrap();
    assert!(ext.peak_dbfs[3].is_some());
    assert!(
        ext.lufs_m.is_none(),
        "LFE must not contribute to program loudness"
    );
    assert!(ext.lufs_s.is_none());
}
