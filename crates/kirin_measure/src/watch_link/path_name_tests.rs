//! Synthetic labels observed through the production Watch writer.
use super::{LocalWatchDisplay, WatchMetadata};
use serde_json::{json, Value};

const BASE: &str = r#"{"v":2,"role":"POST","crest":2.300}"#;
const OWNER: &str = "40100102-1234-4abc-8def-123456789001";

#[test]
fn watch_writer_suppresses_path_shaped_labels_but_keeps_plain_track_titles() {
    let metadata = std::sync::Arc::new(WatchMetadata::default());
    let display = LocalWatchDisplay::new(None, std::sync::Arc::clone(&metadata), 2);
    let temp = tempfile::tempdir().unwrap();
    let path = temp.path().join("synthetic-watch.json");
    for (label, expected) in [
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
    ] {
        metadata.set_name(Some(label));
        #[cfg(windows)]
        let wire = {
            display
                .write_windows_watch(BASE.into(), crate::SignalState::Active, &path, OWNER, true)
                .unwrap();
            std::fs::read_to_string(&path).unwrap()
        };
        #[cfg(not(windows))]
        let wire = display.extend_post(BASE.into(), crate::SignalState::Active, &path, OWNER);
        let (legacy, _) = wire.split_once(",\"link\":").unwrap();
        assert!(legacy.starts_with("{\"v\":2,"));
        assert_eq!(
            serde_json::from_str::<Value>(&wire).unwrap()["meter_display"]["track_name"],
            expected
        );
    }
}
