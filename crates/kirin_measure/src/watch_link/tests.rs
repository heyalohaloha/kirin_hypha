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
        facts: Default::default(),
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

include!("tests_more.rs");

// L-179: this exercises the publishing side, not just Writer append, so the
// exact legacy UTF-8 bytes really go through the normal atomic file path.
#[test]
fn l179_atomic_watch_budget_preserves_legacy_bytes_without_committing_link_sequence() {
    let temp = tempfile::tempdir().unwrap();
    let path = temp.path().join("synthetic-watch.json");
    let metadata = Arc::new(WatchMetadata::default());
    let display = LocalWatchDisplay::new(None, Arc::clone(&metadata), 2);
    metadata.set_link_window(
        Some(100),
        Some(200),
        WatchView::from_codes(2, 3, 1, 1),
        Cause::User,
        false,
    );
    let publish = |text: &str| {
        display
            .write_watch(text.to_owned(), SignalState::Inactive, &path, OWNER, false)
            .unwrap();
        std::fs::read(&path).unwrap()
    };
    let initial: Value = serde_json::from_slice(&publish(BASE)).unwrap();
    assert_eq!(initial["link"]["seq"], 1);

    // Change a facet before falling back; neither fallback publishes a link
    // envelope, so the new semantic change must still be pending afterward.
    metadata.set_link_window(
        Some(100),
        Some(201),
        WatchView::from_codes(1, 2, 1, 0),
        Cause::User,
        false,
    );
    for bytes in [MAX_WATCH_BYTES - 1, MAX_WATCH_BYTES] {
        let base = padded_legacy(bytes).replacen("xxx", "あ", 1);
        assert!(base.contains('あ'));
        assert_eq!(base.len(), bytes);
        let written = publish(&base);
        assert_eq!(written, base.as_bytes());
        let legacy: Value = serde_json::from_slice(&written).unwrap();
        assert!(legacy.get("link").is_none());
        assert_eq!(legacy["role"], "POST");
    }
    let recovered: Value = serde_json::from_slice(&publish(BASE)).unwrap();
    assert_eq!(recovered["link"]["seq"], 2);
    assert_ne!(recovered["view"], initial["view"]);
}
