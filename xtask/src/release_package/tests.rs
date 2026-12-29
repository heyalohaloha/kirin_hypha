use super::*;

#[test]
fn ship_set_is_juce_common_shell_only() {
    let bundles = ship_bundles().unwrap();
    verify_ship_set_shape(&bundles).unwrap();
    assert!(bundles
        .iter()
        .all(|bundle| bundle.source.starts_with("juce_shell/build-universal")));
    assert_eq!(
        bundles
            .iter()
            .filter(|bundle| bundle.spec.kind == BundleKind::Au)
            .count(),
        2
    );
    assert_eq!(
        bundles
            .iter()
            .filter(|bundle| bundle.spec.kind == BundleKind::Vst3)
            .count(),
        2
    );
    assert!(bundles
        .iter()
        .filter(|bundle| bundle.spec.kind == BundleKind::Vst3)
        .all(|bundle| bundle.source.to_string_lossy().contains("/Release/VST3/")));
}

#[test]
fn release_manifest_mentions_all_four_installed_files() {
    let bundles = ship_bundles().unwrap();
    let leaf = package_leaf("1.1.1", false);
    let entries = bundle_entries(&bundles).unwrap();
    let update_check = serde_json::json!({"protocol": 1, "publicKeySha256": ""});
    let json = release_package_metadata::manifest_json(release_package_metadata::ManifestInput {
        version: "1.1.1",
        package_leaf: &leaf,
        sha256: "abc",
        allow_unsigned: false,
        git_dirty: crate::release_gate::GIT_CLEAN_STATE,
        with_aax: false,
        bundles: &entries,
        update_check: &update_check,
    })
    .unwrap();
    for file in [
        "Kirin Hypha PRE.component",
        "Kirin Hypha POST.component",
        "Kirin Hypha PRE.vst3",
        "Kirin Hypha POST.vst3",
    ] {
        assert!(json.contains(file));
    }
    assert!(json.contains("\"ship_set\": \"juce-common-shell\""));
    assert!(json.contains("\"unsigned_smoke_test\": false"));
    let parsed: serde_json::Value = serde_json::from_str(&json).unwrap();
    assert_eq!(parsed["updateCheck"], update_check);
    assert_eq!(parsed["version"], "1.1.1");
    assert_eq!(parsed["package"], format!("{leaf}.zip"));
    assert_eq!(parsed["sha256"], "abc");
    // The release verifier compares this exact JSON string, not a boolean or an empty value.
    assert_eq!(parsed["git_dirty"], serde_json::json!("false"));
}

#[test]
fn aax_opt_in_adds_both_roles_to_metadata_and_install_text() {
    let bundles = ship_bundles().unwrap();
    let aax_bundles = aax_distribution::bundles().unwrap();
    let mut entries = bundle_entries(&bundles).unwrap();
    entries.extend(aax_distribution::metadata_entries(&aax_bundles).unwrap());
    let json = release_package_metadata::manifest_json(release_package_metadata::ManifestInput {
        version: "1.1.1",
        package_leaf: &package_leaf("1.1.1", false),
        sha256: "abc",
        allow_unsigned: false,
        git_dirty: crate::release_gate::GIT_CLEAN_STATE,
        with_aax: true,
        bundles: &entries,
        update_check: &serde_json::json!({"protocol": 1, "publicKeySha256": ""}),
    })
    .unwrap();
    assert!(json.contains("\"ship_set\": \"juce-common-shell+aax\""));
    assert!(json.contains("\"aax_included\": true"));
    assert!(json.contains("Kirin Hypha PRE.aaxplugin"));
    assert!(json.contains("Kirin Hypha POST.aaxplugin"));
    assert!(json.contains("kirin-hypha-macos-aax-notarization.json"));

    let install = release_package_metadata::install_text("1.1.1", true);
    assert!(install.contains("/Library/Application Support/Avid/Audio/Plug-Ins/"));
    assert!(install.contains("AAX/Kirin Hypha PRE.aaxplugin"));
    assert!(install.contains("AAX/Kirin Hypha POST.aaxplugin"));
    // 手で入れる人が上から順にできる事：DAW を終える → 前の物を除く → 写す → 開く。
    let steps = [
        "1. Quit your DAW.",
        "2. Move every Kirin Hypha PRE and POST",
        "PRE Kirin Hypha.vst3 and POST Kirin Hypha.vst3",
        "3. Copy the formats you use.",
        "VST3/Kirin Hypha PRE.vst3 and VST3/Kirin Hypha POST.vst3",
        "4. Open your DAW.",
    ];
    let at: Vec<usize> = steps.iter().map(|s| install.find(s).unwrap()).collect();
    assert!(at.windows(2).all(|w| w[0] < w[1]));
    for folder in ["VST3", "Components"] {
        assert!(install.contains(&format!("   /Library/Audio/Plug-Ins/{folder}/\n")));
        assert!(install.contains(&format!("   ~/Library/Audio/Plug-Ins/{folder}/\n")));
    }
    assert!(!release_package_metadata::install_text("1.1.1", false).contains("AAX"));
}
