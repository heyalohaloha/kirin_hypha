//! Synthetic labels observed through the production Watch writer.
use super::{LocalWatchDisplay, WatchMetadata};
use serde_json::{json, Value};

const BASE: &str = r#"{"v":2,"role":"POST","crest":2.300}"#;
const OWNER: &str = "40100102-1234-4abc-8def-123456789001";

#[test]
fn watch_writer_suppresses_path_shaped_labels_but_keeps_plain_track_titles() {
    let temp = tempfile::tempdir().unwrap();
    for (index, (label, expected)) in [
        (r#"Voice "\Take.wav""#, Value::Null),
        (r"Voice (..\Fixture\Take.wav)", Value::Null),
        (r"Voice [.\Take.wav]", Value::Null),
        (r"Voice \Sessions\Take.wav", Value::Null),
        (r"..\Fixture\Take.wav", Value::Null),
        (r"\Sessions\Take.wav", Value::Null),
        (r".\Take.wav", Value::Null),
        (r"Folder\..\Take.wav", Value::Null),
        (r"Folder\.\Take.wav", Value::Null),
        ("Vox/Dbl", json!("Vox/Dbl")),
        (r"Vox\Dbl", json!(r"Vox\Dbl")),
        ("Bass 2", json!("Bass 2")),
        (r#"合成"\試"#, json!(r#"合成"\試"#)),
    ]
    .into_iter()
    .enumerate()
    {
        // A first write is always due. An unwatched writer spaces the later ones, so on a slow Mac
        // one shared file would still hold the label before.
        let metadata = std::sync::Arc::new(WatchMetadata::default());
        let display = LocalWatchDisplay::new(None, std::sync::Arc::clone(&metadata), 2);
        let path = temp.path().join(format!("synthetic-watch-{index}.json"));
        metadata.set_name(Some(label));
        display
            .write_watch(BASE.into(), crate::SignalState::Active, &path, OWNER, true)
            .unwrap();
        let wire = std::fs::read_to_string(&path).unwrap();
        let (legacy, _) = wire.split_once(",\"link\":").unwrap();
        assert!(legacy.starts_with("{\"v\":2,"));
        assert_eq!(
            serde_json::from_str::<Value>(&wire).unwrap()["meter_display"]["track_name"],
            expected
        );
    }
}
