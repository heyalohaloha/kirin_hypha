use super::*;
use serde_json::json;
use std::path::PathBuf;

fn write(root: &Path, instance: &str, track: Option<serde_json::Value>) -> PathBuf {
    let dir = root.join(instance);
    std::fs::create_dir_all(&dir).unwrap();
    let mut body = json!({"v":2,"role":"PRE","instance_id":instance,"name":"Given"});
    if let Some(track) = track {
        body["meter_display"] = json!({"version":1,"seq":1,"track_name":track});
    }
    let path = dir.join("pre.json");
    std::fs::write(&path, serde_json::to_vec(&body).unwrap()).unwrap();
    path
}

#[test]
fn published_track_name_arrives_changes_and_clears() {
    let root = tempfile::tempdir().unwrap();
    let path = write(root.path(), "pre-a", Some(json!("Vocal")));
    assert_eq!(published_pre_track_name(&path).as_deref(), Some("Vocal"));
    write(root.path(), "pre-a", Some(json!("ボーカル 1")));
    assert_eq!(
        published_pre_track_name(&path).as_deref(),
        Some("ボーカル 1")
    );
    for cleared in [json!(null), json!(""), json!("   ")] {
        write(root.path(), "pre-a", Some(cleared));
        assert_eq!(published_pre_track_name(&path), None);
    }
}

#[test]
fn published_track_name_is_bounded_and_one_line() {
    let root = tempfile::tempdir().unwrap();
    let path = write(root.path(), "pre-a", Some(json!("測".repeat(500))));
    assert_eq!(published_pre_track_name(&path).unwrap(), "測".repeat(80));
    write(
        root.path(),
        "pre-a",
        Some(json!("Dr\nu\tm\u{7}\u{2028}\u{202e}s")),
    );
    assert_eq!(published_pre_track_name(&path).as_deref(), Some("Drums"));
    write(root.path(), "pre-a", Some(json!("/tmp/session")));
    assert_eq!(published_pre_track_name(&path), None);
}

#[test]
fn removed_pre_older_pre_and_unknown_shapes_have_no_track_name() {
    let root = tempfile::tempdir().unwrap();
    let path = write(root.path(), "pre-a", Some(json!("Vocal")));
    std::fs::remove_file(&path).unwrap();
    assert_eq!(published_pre_track_name(&path), None);
    let older = write(root.path(), "pre-old", None);
    assert_eq!(published_pre_track_name(&older), None);
    let odd = write(root.path(), "pre-odd", Some(json!(7)));
    assert_eq!(published_pre_track_name(&odd), None);
    // The older PRE and an unexpected shape stay ordinary candidates.
    let listed = crate::pre_candidates::scan_pre_candidates_in(root.path());
    assert_eq!(listed.len(), 2);
    assert!(listed.iter().all(|c| c.name.as_deref() == Some("Given")));
}

#[test]
fn equal_track_names_stay_with_their_own_pre() {
    let root = tempfile::tempdir().unwrap();
    let first = write(root.path(), "pre-a", Some(json!("Bass")));
    let second = write(root.path(), "pre-b", Some(json!("Bass")));
    assert_ne!(first, second);
    assert_eq!(published_pre_track_name(&first).as_deref(), Some("Bass"));
    assert_eq!(published_pre_track_name(&second).as_deref(), Some("Bass"));
}
