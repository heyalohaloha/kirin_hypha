use super::*;
use serde_json::{json, Value};

fn append(
    legacy: &str,
    sampled_at_ms: Option<u64>,
    channels: usize,
    levels: Option<&[Option<f64>]>,
    name: Option<&str>,
    opened: Option<u64>,
    view: Option<WatchView>,
) -> Option<String> {
    Writer::default().append(
        legacy,
        "fixture-owner",
        &Frame {
            mix_display: None,
            playback_passes: None,
            sampled_at_ms,
            channels,
            levels,
            facts: Default::default(),
            name,
            measurement: None,
            opened,
            touched: None,
            view: view.map(|v| (v, Cause::Host)),
            blind: false,
        },
        FACETS,
    )
}

#[test]
fn watch_wire_codec_keeps_legacy_bytes() {
    let base = r#"{"v":2,"role":"POST","crest":2.300}"#;
    let data = append(
        base,
        Some(10),
        2,
        Some(&[Some(-25.0), Some(f64::NEG_INFINITY)]),
        Some("合成\"\\Take"),
        None,
        None,
    )
    .unwrap();
    let (legacy, _) = data.split_once(",\"link\":").unwrap();
    assert_eq!(format!("{legacy}}}"), base);
    let obj: Value = serde_json::from_str(&data).unwrap();
    assert_eq!(obj["meter_display"]["vu_dbfs_300ms"], json!([-25.0, null]));
    assert_eq!(obj["meter_display"]["track_name"], "合成\"\\Take");
    assert_eq!(obj["editor_opened_at_ms"], Value::Null);
    assert!(obj.get("view").is_none());
}

#[test]
fn watch_wire_future_fields_and_utf8_bound() {
    let name = "測".repeat(80);
    let levels = [Some(-18.567_890_123_456_78); 32];
    let view = WatchView::from_codes(2, 3, 1, 1);
    assert!(WatchView::from_codes(3, 3, 1, 1).is_none());
    assert!(WatchView::from_codes(1, 1, 1, 1).is_none());
    let encode = |pad: usize, t| {
        append(
            &format!(r#"{{"v":2,"name":"{}"}}"#, "x".repeat(pad)),
            t,
            32,
            Some(&levels),
            Some(&name),
            Some(9),
            view,
        )
    };
    let wire = encode(0, Some(10)).unwrap();
    let len: Value = serde_json::from_str(&wire).unwrap();
    assert_eq!(
        len["meter_display"]["vu_dbfs_300ms"]
            .as_array()
            .unwrap()
            .len(),
        32
    );
    assert_eq!(len["view"]["time_range"], "30s");
    let padding = MAX_WATCH_BYTES - wire.len();
    assert_eq!(encode(padding, Some(10)).unwrap().len(), 16_384);
    assert_eq!(encode(padding - 1, Some(10)).unwrap().len(), 16_383);
    let excess = encode(padding + 1, Some(10)).unwrap();
    assert!(excess.len() <= MAX_WATCH_BYTES);
    let excess: Value = serde_json::from_str(&excess).unwrap();
    assert_eq!(excess["link"]["omitted"], json!(["focus"]));
    let unknown: Value = serde_json::from_str(&encode(0, None).unwrap()).unwrap();
    assert_eq!(unknown["meter_display"]["sampled_at_ms"], Value::Null);
    assert_eq!(unknown["meter_display"]["vu_dbfs_300ms"], Value::Null);
}

#[test]
fn watch_wire_track_name_suppression_is_not_partial() {
    for forbidden in [
        " \u{7}\n",
        "https://invalid.example",
        "  h:\n//invalid.example",
        "/tmp/example",
        "~/fixture",
        r"\\localhost\synthetic",
        r"Z:\fixture",
        "d:/fixture",
        "Demo <fixture@example.invalid>",
        "Demo @ Take 2 (fixture@example.invalid)",
    ] {
        assert_eq!(sanitize_track_name(forbidden), None);
    }
    assert_eq!(
        sanitize_track_name(&format!("{} https://invalid.example", "a".repeat(81))),
        None
    );
    let text = format!("合成\"\\\u{7}{}", "試".repeat(90));
    let filtered = sanitize_track_name(&text).unwrap();
    assert_eq!(filtered.chars().count(), 80);
    assert!(filtered.starts_with("合成\"\\"));
    assert_eq!(
        sanitize_track_name("  Vocals @ Take 2 "),
        Some("  Vocals @ Take 2 ".to_owned())
    );
}

#[test]
fn watch_wire_track_name_is_independent_of_the_folder_and_rechecked_on_updates() {
    let fixture = tempfile::tempdir().unwrap();
    let metadata = Arc::new(WatchMetadata::default());
    let display = LocalWatchDisplay::new(None, Arc::clone(&metadata), 1);
    let base = r#"{"v":2}"#.to_owned();
    let read = |path: &Path| -> Value {
        serde_json::from_str(&display.extend(
            base.clone(),
            SignalState::Inactive,
            path,
            "fixture-owner",
        ))
        .unwrap()
    };
    let local_file = fixture.path().join("pre.json");
    metadata.set_name(Some("Synthetic label"));
    assert_eq!(
        read(&local_file)["meter_display"]["track_name"],
        "Synthetic label"
    );
    let missing_parent = fixture.path().join("missing").join("pre.json");
    assert_eq!(
        read(&missing_parent)["meter_display"]["track_name"],
        "Synthetic label"
    );
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let other_writable = fixture.path().join("other-writable");
        std::fs::create_dir(&other_writable).unwrap();
        std::fs::set_permissions(&other_writable, std::fs::Permissions::from_mode(0o770)).unwrap();
        assert_eq!(
            read(&other_writable.join("pre.json"))["meter_display"]["track_name"],
            "Synthetic label"
        );
    }
    metadata.set_name(Some("file://synthetic"));
    assert_eq!(
        read(&local_file)["meter_display"]["track_name"],
        Value::Null
    );
    metadata.set_name(Some("Another synthetic"));
    metadata.set_name(None);
    assert_eq!(
        read(&local_file)["meter_display"]["track_name"],
        Value::Null
    );
}

#[test]
fn watch_wire_same_labels_do_not_merge_or_rekey_local_producers() {
    let fixture = tempfile::tempdir().unwrap();
    let path = fixture.path().join("post.json");
    let left = Arc::new(WatchMetadata::default());
    let right = Arc::new(WatchMetadata::default());
    let left_wire = LocalWatchDisplay::new(None, Arc::clone(&left), 1);
    let right_wire = LocalWatchDisplay::new(None, Arc::clone(&right), 1);
    let next_wire = LocalWatchDisplay::new(None, Arc::default(), 1);
    let base_left = r#"{"v":2,"instance_id":"fixture-post-A","paired_pre_instance_id":"fixture-pre-A","lufs_m":-18.000}"#;
    let base_right = r#"{"v":2,"instance_id":"fixture-post-B","paired_pre_instance_id":"fixture-pre-B","lufs_m":-21.000}"#;
    let base_next = r#"{"v":2,"instance_id":"fixture-post-C","paired_pre_instance_id":"fixture-pre-C","lufs_m":-23.000}"#;
    let read = |writer: &LocalWatchDisplay, base: &str| -> Value {
        let serialized =
            writer.extend(base.to_owned(), SignalState::Active, &path, "fixture-owner");
        let (legacy, _) = serialized.split_once(",\"link\":").unwrap();
        assert_eq!(format!("{legacy}}}"), base);
        serde_json::from_str(&serialized).unwrap()
    };

    left.set_name(Some("合成・同じトラック名"));
    right.set_name(Some("合成・同じトラック名"));
    let original_a = read(&left_wire, base_left);
    let original_b = read(&right_wire, base_right);
    left.set_name(Some("合成・左だけ改名"));
    let changed_a = read(&left_wire, base_left);
    assert_eq!(read(&right_wire, base_right), original_b);
    assert_eq!(changed_a["instance_id"], original_a["instance_id"]);
    assert_eq!(
        changed_a["paired_pre_instance_id"],
        original_a["paired_pre_instance_id"]
    );
    assert_eq!(changed_a["lufs_m"], original_a["lufs_m"]);
    assert_eq!(
        changed_a["meter_display"]["vu_dbfs_300ms"],
        original_a["meter_display"]["vu_dbfs_300ms"]
    );
    assert_eq!(
        read(&next_wire, base_next)["meter_display"]["track_name"],
        Value::Null
    );
    assert_ne!(original_a["instance_id"], original_b["instance_id"]);

    assert_eq!(
        original_a["meter_display"]["track_name"],
        "合成・同じトラック名"
    );
    assert_eq!(
        original_b["meter_display"]["track_name"],
        "合成・同じトラック名"
    );
    assert_eq!(changed_a["meter_display"]["track_name"], "合成・左だけ改名");
}
