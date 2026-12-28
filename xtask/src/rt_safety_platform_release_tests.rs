#[test]
fn reaper_listen_tests_are_built_and_executed_on_both_platforms() {
    let gate = source_fixture!(include_str!("../../scripts/test_release_source.sh"));
    let ci = source_fixture!(include_str!("../../.github/workflows/ci.yml"));
    let targets = gate
        .split("JUCE_TEST_TARGETS=(")
        .nth(1)
        .unwrap()
        .split(')')
        .next()
        .unwrap();
    let selection = gate
        .lines()
        .find_map(|line| line.strip_prefix("JUCE_TEST_REGEX='^("))
        .unwrap()
        .trim_end_matches(")$'");
    let windows = ci
        .split("- name: Validate REAPER LISTEN contracts and product flow")
        .nth(1)
        .expect("Windows runs the same REAPER contracts")
        .split("- name:")
        .next()
        .unwrap();
    let windows_targets = ci
        .split("- name: Check Windows native build inventory")
        .nth(1)
        .unwrap()
        .split("- name:")
        .next()
        .unwrap();
    let windows_tests = windows
        .lines()
        .find(|line| line.contains("ctest --test-dir"))
        .unwrap()
        .split("-R '^(")
        .nth(1)
        .unwrap()
        .trim_end_matches(")$'");
    for (target, test) in [
        ("Kirin_reaper_clock_Tests", "kirin_reaper_clock"),
        (
            "Kirin_reaper_correspondence_Tests",
            "kirin_reaper_correspondence",
        ),
        ("Kirin_reaper_fault_Tests", "kirin_reaper_fault"),
        (
            "KirinReaperListenProductTests",
            "kirin_reaper_listen_mono_product",
        ),
        (
            "KirinReaperListenProductTests",
            "kirin_reaper_listen_stereo_product",
        ),
        ("KirinChainTraceTests", "kirin_chain_trace"),
        ("KirinListenTextLayoutTests", "kirin_listen_text_layout"),
        (
            "KirinHostContentClockPolicyTests",
            "kirin_host_content_clock_policy",
        ),
    ] {
        assert!(
            targets.split_whitespace().any(|name| name == target),
            "release build misses {target}"
        );
        assert!(
            selection.split('|').any(|name| name == test),
            "release execution misses {test}"
        );
        assert!(
            windows_targets
                .split_whitespace()
                .any(|name| name == target),
            "Windows build misses {target}"
        );
        assert!(
            windows_tests.split('|').any(|name| name == test),
            "Windows execution misses {test}"
        );
    }
    let macos = ci
        .split("  release-source:\n")
        .nth(1)
        .unwrap()
        .split("  auval-arm64:")
        .next()
        .unwrap();
    assert!(macos.contains("bash scripts/test_release_source.sh"));
    let lightweight = source_fixture!(include_str!("../../scripts/test_lightweight_contract.sh"));
    for script in [
        "analyze_chain_trace.test.mjs",
        "listen_text_inventory.test.mjs",
    ] {
        assert!(lightweight.contains(script));
    }
}

#[test]
fn release_inventory_checks_all_registered_tests_before_the_selective_build() {
    let gate = source_fixture!(include_str!("../../scripts/test_release_source.sh"));
    let check = gate
        .find("run node scripts/check_native_test_inventory.mjs")
        .unwrap();
    assert!(check < gate.find("run cmake --build").unwrap());
    for argument in [
        "--group \"$JUCE_TEST_COUNT\" \"$JUCE_TEST_REGEX\"",
        "--group \"$UPDATE_INTEGRATION_COUNT\" \"$UPDATE_INTEGRATION_REGEX\"",
        "--exclusions scripts/release_native_test_exclusions.json",
    ] {
        assert!(gate.contains(argument));
    }
    let lightweight = source_fixture!(include_str!("../../scripts/test_lightweight_contract.sh"));
    assert!(lightweight.contains("node --test scripts/check_native_test_inventory.test.mjs"));
}
