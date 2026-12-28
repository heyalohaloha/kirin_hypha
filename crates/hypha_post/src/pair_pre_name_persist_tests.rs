use super::{sanitize_name, HyphaPostParams};
use nih_plug::prelude::Params;

#[test]
fn persistent_set_recovers_only_the_replaced_value() {
    use nih_plug::params::persist::PersistentField;
    let cell = std::sync::RwLock::new(String::new());
    let poison = |text: &str| {
        assert!(std::panic::catch_unwind(|| {
            let mut writer = cell.write().unwrap();
            *writer = text.to_owned();
            panic!("writer failed");
        })
        .is_err());
    };
    poison("old");
    PersistentField::set(&cell, "saved".to_owned());
    assert_eq!(*cell.read().unwrap(), "saved");
    poison("new");
    assert_eq!(PersistentField::map(&cell, String::clone), "new");
    assert!(cell.is_poisoned());
}

#[test]
fn pair_pre_name_roundtrip_empty() {
    let original = "";
    let params = HyphaPostParams::default();
    *params.pair.name.write().unwrap() = original.into();
    let fields = params.serialize_fields();
    assert_eq!(
        fields.get("pair_pre_name").unwrap(),
        &format!("\"{original}\"")
    );
    let restored = HyphaPostParams::default();
    *restored.pair.name.write().unwrap() = "replace-me".into();
    restored.deserialize_fields(&fields);
    assert_eq!(*restored.pair.name.read().unwrap(), original);
}

#[test]
fn pair_pre_name_roundtrip_ascii_16() {
    let original = "AbcDefGhi1234567";
    assert_eq!(original.chars().count(), 16);
    let params = HyphaPostParams::default();
    *params.pair.name.write().unwrap() = original.into();
    let fields = params.serialize_fields();
    assert_eq!(
        fields.get("pair_pre_name").unwrap(),
        &format!("\"{original}\"")
    );
    let restored = HyphaPostParams::default();
    *restored.pair.name.write().unwrap() = "replace-me".into();
    restored.deserialize_fields(&fields);
    assert_eq!(*restored.pair.name.read().unwrap(), original);
}

#[test]
fn pair_pre_name_sanitize_truncates_over_16() {
    let params = HyphaPostParams::default();
    *params.pair.name.write().unwrap() = sanitize_name("0123456789日本語ABCDEZ");
    let fields = params.serialize_fields();
    let restored = HyphaPostParams::default();
    restored.deserialize_fields(&fields);
    assert_eq!(*restored.pair.name.read().unwrap(), "0123456789日本語ABC");
}

#[test]
fn pair_pre_name_sanitize_keeps_non_ascii() {
    let params = HyphaPostParams::default();
    *params.pair.name.write().unwrap() = sanitize_name("低音 Snare 🎵");
    let fields = params.serialize_fields();
    let restored = HyphaPostParams::default();
    restored.deserialize_fields(&fields);
    assert_eq!(*restored.pair.name.read().unwrap(), "低音 Snare 🎵");
}

#[test]
fn pair_pre_name_sanitize_strips_control_chars() {
    let params = HyphaPostParams::default();
    *params.pair.name.write().unwrap() = sanitize_name("\x00Snare\n\t\x7f");
    let fields = params.serialize_fields();
    let restored = HyphaPostParams::default();
    restored.deserialize_fields(&fields);
    assert_eq!(*restored.pair.name.read().unwrap(), "Snare");
}
