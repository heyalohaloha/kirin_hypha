//! N1825：3 秒の窓の印は、動いている間の JSON（PRE・POST）と、保存の形（N1851・B-12756 の決め）に入る。
use crate::plugin_data::{PluginDataFile, Role};
use crate::{serialize_pre_json, MeasureResult, SignalState};

#[test]
fn n1825_live_pre_json_carries_the_psr_window_marker() {
    let json = serialize_pre_json(
        "iid",
        "name",
        SignalState::Active,
        &MeasureResult::default(),
    );
    let value: serde_json::Value = serde_json::from_str(&json).unwrap();
    assert_eq!(value["psr_window_ms"], 3000);
}

#[test]
fn n1825_live_post_json_carries_the_psr_window_marker() {
    let json = super::serialize_post_json(
        "iid",
        SignalState::Active,
        None,
        &MeasureResult::default(),
        "",
        0.0,
    );
    let value: serde_json::Value = serde_json::from_str(&json).unwrap();
    assert_eq!(value["psr_window_ms"], 3000);
}

fn saved_post() -> PluginDataFile {
    PluginDataFile::new(
        "iid".into(),
        "ph".into(),
        "instance".into(),
        Role::Post,
        None,
        48_000,
        None,
        None,
        None,
        None,
    )
}

#[test]
fn n1851_saved_plugin_data_carries_the_psr_window_marker_once() {
    let json = serde_json::to_string(&saved_post()).unwrap();
    assert_eq!(json.matches("psr_window_ms").count(), 1, "{json}");
    let value: serde_json::Value = serde_json::from_str(&json).unwrap();
    assert_eq!(value["psr_window_ms"], 3000);
}

#[test]
fn n1851_a_file_without_the_marker_is_read_as_the_old_definition() {
    let new = saved_post();
    let mut value = serde_json::to_value(&new).unwrap();
    assert!(value
        .as_object_mut()
        .unwrap()
        .remove("psr_window_ms")
        .is_some());
    let old: PluginDataFile = serde_json::from_value(value).unwrap();
    assert_eq!(old.psr_window_ms, None);
    assert!(old.same_psr_definition(&old.clone()));
    assert!(!old.same_psr_definition(&new));
    assert!(!new.same_psr_definition(&old));
}
