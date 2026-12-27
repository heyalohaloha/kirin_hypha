use super::super::*;
use serde::Deserialize;
use serde_json::{json, Value};

const PATH: &str = "synthetic/context.json";
const PRE: &str = r#"{"v":2,"role":"PRE","crest":2.300}"#;
const POST: &str = r#"{"v":2,"role":"POST","crest":4.100}"#;

fn emitted(display: &LocalWatchDisplay, legacy: &str, owner: &str) -> Value {
    let wire = display.extend(legacy.into(), SignalState::Inactive, Path::new(PATH), owner);
    assert_eq!(
        format!("{}}}", wire.split_once(",\"link\":").unwrap().0),
        legacy
    );
    serde_json::from_str(&wire).unwrap()
}

#[test]
fn watch_context_contract_headless_changed_same_blind_and_owner_scope() {
    let pre_metadata = Arc::new(WatchMetadata::default());
    let post_metadata = Arc::new(WatchMetadata::default());
    let pre = LocalWatchDisplay::new(None, Arc::clone(&pre_metadata), 2);
    let post = LocalWatchDisplay::new(None, Arc::clone(&post_metadata), 2);

    pre_metadata.set_measurement(Measurement::from_code(1));
    post_metadata.set_measurement(Measurement::from_code(2));
    let one = emitted(&pre, PRE, "pre-synthetic");
    assert_eq!(
        one["context"],
        json!({"version":1,"seq":1,"measurement":"track"})
    );
    assert!(one.get("view").is_none());
    assert!(one["focus"]["opened_at_ms"].is_null());
    assert_eq!(
        emitted(&post, POST, "post-synthetic")["context"]["measurement"],
        "2mix"
    );

    pre_metadata.set_measurement(Measurement::from_code(1));
    assert_eq!(emitted(&pre, PRE, "pre-synthetic")["link"]["seq"], 1);
    pre_metadata.set_measurement(Measurement::from_code(2));
    let two = emitted(&pre, PRE, "pre-synthetic");
    assert_eq!(
        two["context"],
        json!({"version":1,"seq":2,"measurement":"2mix"})
    );
    assert_eq!(two["link"]["seq"], 2);

    pre_metadata.set_link_window(
        Some(100),
        None,
        WatchView::from_codes(1, 1, 1, 0),
        Cause::Host,
        true,
    );
    pre_metadata.set_measurement(Measurement::from_code(1));
    let blind = emitted(&pre, PRE, "pre-synthetic");
    assert_eq!(blind["link"]["hold"], "blind");
    assert!(blind.get("view").is_none());
    assert_eq!(blind["context"]["measurement"], "track");
    assert_eq!(blind["context"]["seq"], blind["link"]["seq"]);
    assert!(blind["context"]["seq"].as_u64().unwrap() > 2);

    let replacement = emitted(&pre, PRE, "new-pre-synthetic");
    assert_eq!(replacement["context"]["seq"], 1);
    pre_metadata.set_measurement(Measurement::from_code(255));
    let absent = emitted(&pre, PRE, "new-pre-synthetic");
    assert!(absent.get("context").is_none());
    assert_eq!(absent["link"]["seq"], 2);
    assert_eq!(Measurement::from_code(0), None);
    assert_eq!(emitted(&post, POST, "post-synthetic")["context"]["seq"], 1);
}

#[test]
fn watch_context_contract_budget_omits_focus_then_context_and_legacy_still_reads() {
    #[derive(Deserialize)]
    struct Legacy {
        v: u8,
        role: String,
        crest: f64,
    }
    let frame = Frame {
        playback_passes: None,
        mix_display: None,
        name: None,
        measurement: Some(Measurement::Track),
        channels: 2,
        sampled_at_ms: Some(100),
        levels: Some(&[Some(-20.0), Some(-18.0)]),
        facts: Default::default(),
        opened: Some(10),
        touched: Some(20),
        view: WatchView::from_codes(1, 1, 1, 0).map(|v| (v, Cause::Host)),
        blind: false,
    };
    let plain = Writer::default()
        .append(POST, "post-synthetic", &frame, FACETS)
        .unwrap();
    let old: Legacy = serde_json::from_str(&plain).unwrap();
    assert_eq!((old.v, old.role.as_str(), old.crest), (2, "POST", 4.1));
    assert_eq!(
        plain.split_once(",\"link\":").unwrap().0,
        POST.trim_end_matches('}')
    );
    let full: Value = serde_json::from_str(&plain).unwrap();
    assert!(serde_json::to_string(&full["context"]).unwrap().len() <= 96);
    let mut focus_only = false;
    let mut context_also = false;
    for extra in 0..256 {
        let pad = "x".repeat(MAX_WATCH_BYTES - plain.len() + extra);
        let legacy = POST.replace("4.100", &format!("4.100,\"pad\":\"{pad}\""));
        let Some(wire) = Writer::default().append(&legacy, "post-synthetic", &frame, FACETS) else {
            continue;
        };
        assert!(wire.len() <= MAX_WATCH_BYTES);
        let value: Value = serde_json::from_str(&wire).unwrap();
        match value["link"]["omitted"] {
            ref v if v == &json!(["focus"]) => {
                focus_only = true;
                assert!(value.get("context").is_some());
            }
            ref v if v == &json!(["focus", "context"]) => {
                context_also = true;
                assert!(value.get("context").is_none());
                assert!(value.get("view").is_some());
                assert_eq!(value["crest"], 4.1);
            }
            _ => {}
        }
    }
    assert!(focus_only && context_also);
}
