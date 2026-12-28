#[test]
fn certified_hosts_use_native_complete_identity_before_audio_callbacks() {
    let reader = source_fixture!(include_str!(
        "../../juce_shell/src/HostExecutableIdentity.cpp"
    ));
    let live = source_fixture!(include_str!(
        "../../juce_shell/src/HyphaLiveCompareClockPolicy.h"
    ));
    let chain = source_fixture!(include_str!("../../juce_shell/src/HyphaChainClockPolicy.h"));
    let format = source_fixture!(include_str!(
        "../../juce_shell/src/PluginProcessorFormat.cpp"
    ));
    let rt = source_fixture!(include_str!(
        "../../juce_shell/src/PluginProcessorLiveCompareRealtime.cpp"
    ));
    let cmake = source_fixture!(include_str!("../../juce_shell/cmake/LiveCompare.cmake"));
    let ci = source_fixture!(include_str!("../../.github/workflows/ci.yml"));
    let gate = source_fixture!(include_str!("../../scripts/test_release_source.sh"));
    assert!(reader.contains("juce::File::hostApplicationPath"));
    assert!(reader.contains("identity.version = app.getVersion()"));
    assert!(reader.contains("GetFileVersionInfoW") && reader.contains("FileVersion"));
    assert!(reader.contains("identity.version = fileVersionString (executable)"));
    assert!(reader.contains("identity.fileVersion = executable.getVersion()"));
    assert!(live.contains("wrapperType_AAX ? host.fileVersion : host.version"));
    for policy in [live, chain] {
        assert!(policy.contains("host_identity::current()"));
        assert!(!policy.contains("executable.getVersion()"));
    }
    assert!(format.contains("live_compare_clock_policy::current (wrapperType, sampleRate)"));
    assert!(!rt.contains("host_identity") && !rt.contains("clock_policy::current"));
    for source in [cmake, ci, gate] {
        assert!(
            source.contains("KirinHostIdentityTests") && source.contains("kirin_host_identity")
        );
    }
}

#[test]
fn product_runtime_contracts_are_registered_in_platform_gates() {
    let ci = source_fixture!(include_str!("../../.github/workflows/ci.yml"));
    let source_gate = source_fixture!(include_str!("../../scripts/test_release_source.sh"));
    let root_cmake = source_fixture!(include_str!("../../juce_shell/CMakeLists.txt")).to_owned()
        + source_fixture!(include_str!(
            "../../juce_shell/cmake/PairPreviewTests.cmake"
        ))
        + source_fixture!(include_str!(
            "../../juce_shell/cmake/ReferenceAudioStreamingTests.cmake"
        ));
    assert!(root_cmake.contains("include(cmake/ReferenceAudioStreamingTests.cmake)"));
    let cmake = source_fixture!(include_str!("../../juce_shell/cmake/LocalBlind.cmake"));
    let portable = source_fixture!(include_str!(
        "../../juce_shell/cmake/LocalBlindPortable.cmake"
    ));
    assert!(cmake.contains("include(${CMAKE_CURRENT_LIST_DIR}/LocalBlindPortable.cmake)"));
    assert!(cmake.contains("kirin_add_local_blind_portable_contracts"));
    for target in [
        "KirinLocalBlindCaptureTests",
        "KirinLocalBlindCaptureServiceTests",
        "KirinLocalBlindTrialTests",
        "KirinLocalBlindPreparationTests",
        "KirinLocalBlindHostContextTests",
        "KirinLocalBlindProductTests",
        "KirinEditorSurfaceProductTests",
        "KirinLayoutSliceCoverage",
    ] {
        assert!(ci.contains(target));
        assert!(source_gate.contains(target));
        assert!(cmake.contains(target) || portable.contains(target));
    }
    for (target, test_name) in [
        (
            "KirinCaptureWorkAttachmentTests",
            "kirin_capture_work_attachment",
        ),
        (
            "KirinReferenceAuditionRuntimeTests",
            "kirin_reference_audition_runtime",
        ),
        (
            "KirinReferenceAudioPagesTests",
            "kirin_reference_audio_pages",
        ),
        (
            "KirinReferenceAudioStreamingTests",
            "kirin_reference_audio_streaming",
        ),
        (
            "KirinPairPreviewLifetimeTests",
            "kirin_pair_preview_lifetime",
        ),
    ] {
        assert!(root_cmake.contains(target) && root_cmake.contains(test_name));
        assert!(ci.contains(target) && ci.contains(test_name));
        assert!(source_gate.contains(target) && source_gate.contains(test_name));
    }
    let windows_editor_gate = "ctest --test-dir $env:HYPHA_WINDOWS_BUILD_DIR -C Release --output-on-failure --output-junit \"$env:HYPHA_WINDOWS_BUILD_DIR/ci-validate-local-pre-post-blind-and-complete-product-flow-1.xml\" --no-tests=error -R '^(kirin_local_blind_.*|kirin_editor_surface_product|kirin_editor_ordinary_.*|kirin_editor_layout_slice_coverage|kirin_shortcut_(pre|post)_actions|kirin_shortcut_windows_space_model|kirin_watch_transient_editor|kirin_watch_transient_view)$'";
    assert!(ci.lines().any(|line| line.trim() == windows_editor_gate));
    let live_compare = source_fixture!(include_str!("../../juce_shell/cmake/LiveCompare.cmake"));
    assert!(root_cmake.contains("include(cmake/LiveCompare.cmake)"));
    for (definition, target, test) in [
        (
            live_compare,
            "KirinLiveCompareTimingTests",
            "kirin_live_compare_timing",
        ),
        (
            cmake,
            "KirinLiveTimingProductTests",
            "kirin_live_timing_product",
        ),
    ] {
        assert!(definition.contains(target) && definition.contains(test));
        assert!(ci.contains(target) && source_gate.contains(target) && source_gate.contains(test));
    }
    assert!(live_compare.contains("KirinLiveCompareCorrespondenceTests"));
    assert!(live_compare.contains("kirin_live_compare_correspondence"));
    assert!(ci.contains("KirinLiveCompareCorrespondenceTests"));
    assert!(live_compare.contains("KirinLiveCompareSessionTests"));
    assert!(live_compare.contains("kirin_live_compare_session"));
    assert!(ci.contains("KirinLiveCompareSessionTests"));
    assert!(live_compare.contains("KirinLiveCompareMatchTests"));
    assert!(ci.contains("KirinLiveCompareMatchTests"));
    assert!(ci.contains(
        "-R '^(kirin_live_compare_(correspondence|timing|session|match|loop|loop_feasibility|completion|authority|reentry|gain_snapshot)|kirin_live_blind_session)$'"
    ));
    assert!(source_gate.contains("KirinLiveCompareMatchTests"));
    assert!(source_gate.contains("KirinLiveCompareSessionTests"));
    assert!(source_gate.contains("KirinLiveCompareCorrespondenceTests"));
    // PIN to Blind and the offset warning run the real processors through the live ring of each
    // platform: the macOS source gate and the Windows CI both execute them.
    let local_blind = source_fixture!(include_str!("../../juce_shell/cmake/LocalBlind.cmake"));
    assert!(local_blind.contains("KirinLiveComparePinProductTests"));
    assert!(local_blind.contains("kirin_live_compare_pin_product"));
    assert!(source_gate.contains("KirinLiveComparePinProductTests"));
    assert!(local_blind.contains("KirinLiveCompareOffsetProductTests"));
    assert!(local_blind.contains("kirin_live_compare_offset_product"));
    assert!(source_gate.contains("KirinLiveCompareOffsetProductTests"));
    assert!(local_blind.contains("KirinLiveCompareAaxGroupProductTests"));
    assert!(local_blind.contains("kirin_live_compare_aax_group_product"));
    assert!(source_gate.contains("KirinLiveCompareAaxGroupProductTests"));
    // INV-LC25: the chain timing runs the real processors and ring on both platforms too.
    assert!(local_blind.contains("KirinLiveChainTimingProductTests"));
    assert!(local_blind.contains("kirin_live_chain_timing_product"));
    assert!(source_gate.contains("KirinLiveChainTimingProductTests"));
    assert!(source_gate.contains("kirin_live_chain_timing_product"));
    assert!(ci.contains("KirinLiveChainTimingProductTests"));
    assert!(
        !local_blind.contains("if(NOT WIN32)\n        add_executable(KirinLiveCompare"),
        "the live compare product tests are built on Windows too"
    );
    assert!(ci.contains("--target KirinWindowsPreflight"));
    assert!(
        ci.contains("-R '^kirin_live_.*(product|restore-active|restore-invalid|restore-preparing|restore-approval|held|finishing|out-of-range|reuse-held|restore-matched-listen)$'")
    );
    for target in [
        "KirinLiveCompareLoopTests",
        "KirinLiveCompareTimingTests",
        "KirinLiveTimingProductTests",
        "KirinLiveCompareLoopFeasibilityTests",
        "KirinLiveBlindProductTests",
        "KirinLiveRecoveryProductTests",
        "KirinLiveCompareLifecycleTests",
        "Kirin_live_blind_session_Tests",
        "Kirin_live_compare_completion_Tests",
        "Kirin_live_compare_authority_Tests",
        "KirinLiveCompare_reentry_Tests",
        "KirinLiveCompare_gain_snapshot_Tests",
        "KirinLiveReentryProductTests",
    ] {
        assert!(ci.contains(target) && source_gate.contains(target));
    }
    assert!(live_compare.contains("foreach(contract IN ITEMS reentry gain_snapshot)"));
    assert!(live_compare.contains("add_test(NAME kirin_live_compare_${contract}"));
    assert!(local_blind.contains("KirinLiveReentryProductTests"));
    assert!(local_blind.contains("add_test(NAME kirin_live_reentry_${scenario}_product"));
    // The source script declares one finite base and an explicit Apple-only tail.
    // Resolve the audited, finite alternatives; never execute the shell or CTest here.
    fn expand(input: &mut std::iter::Peekable<std::str::Chars<'_>>, group: bool) -> Vec<String> {
        let mut alternatives = Vec::new();
        let mut prefix = vec![String::new()];
        while let Some(c) = input.next() {
            match c {
                '|' => {
                    alternatives.append(&mut prefix);
                    prefix.push(String::new());
                }
                ')' => {
                    assert!(group, "unmatched selector close");
                    alternatives.append(&mut prefix);
                    return alternatives;
                }
                '(' => {
                    let choices = expand(input, true);
                    prefix = prefix
                        .iter()
                        .flat_map(|p| choices.iter().map(move |c| p.clone() + c))
                        .collect();
                }
                c if c.is_ascii_alphanumeric() || c == '_' || c == '-' => {
                    for part in &mut prefix {
                        part.push(c);
                    }
                }
                _ => panic!("unverifiable test selector character: {c:?}"),
            }
        }
        assert!(!group, "unclosed native selector group");
        alternatives.append(&mut prefix);
        assert!(alternatives.iter().all(|s| !s.is_empty()));
        alternatives
    }
    let mut selected = Vec::new();
    let mut base_count = 0;
    let mut count_pins = 0;
    let mut saw_base = false;
    for line in source_gate.lines() {
        let darwin = line.starts_with("  ");
        let line = line.trim();
        if let Some(body) = line
            .strip_prefix("JUCE_TEST_REGEX='^(")
            .and_then(|s| s.strip_suffix(")$'"))
        {
            assert!(
                !darwin && !saw_base,
                "native inventory must have a single base"
            );
            saw_base = true;
            selected.extend(expand(&mut body.chars().peekable(), false));
        } else if let Some(append) =
            line.strip_prefix("JUCE_TEST_REGEX=\"${JUCE_TEST_REGEX:0:${#JUCE_TEST_REGEX}-2}|")
        {
            assert!(saw_base);
            assert_eq!(
                darwin,
                base_count != 0,
                "late selector must be inside the Darwin tail"
            );
            let body = append
                .strip_suffix(")\\$\"")
                .or_else(|| append.strip_suffix(")$\""))
                .expect("appended selector must preserve the end anchor");
            selected.extend(expand(&mut body.chars().peekable(), false));
        } else if let Some(pin) = line.strip_prefix("JUCE_TEST_COUNT=") {
            let count: usize = pin.parse().expect("native test count pin");
            assert_eq!(
                count,
                selected.len(),
                "native gate selection and count must agree"
            );
            assert_eq!(
                selected
                    .iter()
                    .collect::<std::collections::BTreeSet<_>>()
                    .len(),
                count,
                "native gate must not count the same test twice"
            );
            if darwin {
                assert!(count > base_count);
            } else {
                assert_eq!(base_count, 0);
                base_count = count;
            }
            count_pins += 1;
        }
    }
    assert!(saw_base);
    assert_eq!(count_pins, 2, "pin common and Darwin inventories");
    for test in [
        "kirin_native_storage_guard_setup",
        "kirin_native_storage_guard_cleanup",
        "kirin_native_storage_guard_contract",
        "kirin_live_publication_PRE_storage-only",
        "kirin_live_publication_POST_storage-only",
        "kirin_editor_surface_product",
        "kirin_pair_preview_lifetime",
        "kirin_reference_audio_streaming",
        "kirin_live_compare_correspondence",
        "kirin_live_compare_timing",
        "kirin_live_timing_product",
        "kirin_live_compare_session",
        "kirin_live_compare_match",
        "kirin_live_compare_pin_product",
        "kirin_live_compare_offset_product",
        "kirin_live_compare_aax_group_product",
        "kirin_live_compare_reentry",
        "kirin_live_compare_gain_snapshot",
        "kirin_live_reentry_stop_product",
        "kirin_live_reentry_seek_product",
        "kirin_live_reentry_clock_product",
        "kirin_live_reentry_restore_product",
        "kirin_live_reentry_end_product",
        "kirin_live_reentry_blind-stop_product",
        "kirin_live_reentry_compensation_product",
        "kirin_live_reentry_seek-odd_product",
        "kirin_live_reentry_pending-odd_product",
        "kirin_live_reentry_proof-odd_product",
        "kirin_live_reentry_pair-clear_product",
        "kirin_live_reentry_pair-set_product",
        "kirin_live_reentry_clock-blind_product",
        "kirin_live_reentry_preparing-clock_product",
        "kirin_live_reentry_preparing-stop_product",
        "kirin_live_reentry_reuse_product",
        "kirin_live_reentry_pending-end_product",
        "kirin_live_reentry_restore-blind_product",
        "kirin_live_reentry_failure-named_product",
        "kirin_live_reentry_preparing-dc_product",
        "kirin_live_reentry_preparing-content_product",
        "kirin_live_reentry_preparing-seek_product",
    ] {
        assert!(
            selected.iter().any(|entry| entry == test),
            "native gate does not execute {test}"
        );
    }
}

#[test]
fn every_native_test_requires_the_read_only_real_storage_fixture() {
    let cmake = source_fixture!(include_str!("../../juce_shell/CMakeLists.txt"));
    assert!(cmake.trim_end().ends_with(
        "include(cmake/NativeStorageGuard.cmake)\ninclude(cmake/NativeTestTargets.cmake)\ninclude(cmake/NativeTestLabels.cmake)"
    ));
    // The suffix may aggregate targets and append labels, but must not register or bypass tests.
    let aggregate = source_fixture!(include_str!(
        "../../juce_shell/cmake/NativeTestTargets.cmake"
    ));
    assert!(!aggregate.contains("add_test("));
    let labels = source_fixture!(include_str!(
        "../../juce_shell/cmake/NativeTestLabels.cmake"
    ));
    for forbidden in [
        "add_test(",
        "include(",
        "add_subdirectory(",
        "set_tests_properties(",
        "FIXTURES_",
        "DISABLED",
        "execute_process(",
    ] {
        assert!(
            !labels.contains(forbidden),
            "labels may only annotate guarded tests: {forbidden}"
        );
    }
    assert!(labels.contains("get_property(kirin_label_tests DIRECTORY PROPERTY TESTS)"));
    let mutations: Vec<_> = labels
        .lines()
        .map(str::trim)
        .filter(|line| line.starts_with("set_property("))
        .collect();
    assert_eq!(mutations, [
        "set_property(TEST \"${test}\" APPEND PROPERTY LABELS \"hypha-all\" \"hypha-${domain}\")"
    ]);
    let guard = source_fixture!(include_str!(
        "../../juce_shell/cmake/NativeStorageGuard.cmake"
    ));
    for contract in [
        "get_property(kirin_hypha_native_tests DIRECTORY PROPERTY TESTS)",
        "FIXTURES_SETUP kirin_real_storage",
        "FIXTURES_CLEANUP kirin_real_storage",
        "APPEND PROPERTY FIXTURES_REQUIRED kirin_real_storage",
        "KIRIN_HYPHA_TEST_STORAGE_ROOT=${kirin_path_root}",
        "native_storage_guard.test.mjs",
        "native_storage_guard_setup_stability.test.mjs",
    ] {
        assert!(
            guard.contains(contract),
            "missing native storage guard: {contract}"
        );
    }
    let fixture = source_fixture!(include_str!(
        "../../juce_shell/tests/live_compare_publication_product_test.cpp"
    ));
    let isolated = fixture
        .find("Controller::placeUnderForTest (sandbox.directory())")
        .unwrap();
    let checked = fixture
        .find("requirePublicationStorage (sandbox.directory())")
        .unwrap();
    let processors = fixture
        .find("juce::ScopedJuceInitialiser_GUI initialise")
        .unwrap();
    assert!(isolated < checked && checked < processors);
    let modes = source_fixture!(include_str!(
        "../../juce_shell/cmake/LivePublicationTests.cmake"
    ));
    assert!(modes.contains("foreach(role IN ITEMS PRE POST)"));
    assert!(modes.contains("state-only shared-ring storage-only"));
    let storage = source_fixture!(include_str!(
        "../../juce_shell/cmake/StoragePathsTests.cmake"
    ));
    let release = source_fixture!(include_str!("../../scripts/test_release_source.sh"));
    assert!(storage.contains("foreach(scenario environment sandbox defaults relative unwritable)"));
    assert!(release.contains("KirinStoragePathsTests"));
    for scenario in [
        "environment",
        "sandbox",
        "defaults",
        "relative",
        "unwritable",
    ] {
        assert!(release.contains(&format!("kirin_storage_paths_{scenario}")));
    }
}

#[test]
fn visible_guide_action_accepts_pending_connection_before_opening_received_guide_details() {
    let action = source_fixture!(include_str!("../../juce_shell/src/PluginEditorMenu.cpp"));
    let connect = action
        .find("processorRef.acceptPreDisplayConnection()")
        .expect("the visible guide action accepts a pending connection");
    let details = action.find("if (! guide.guideAvailable").unwrap();
    assert!(action.contains("processorRef.pendingPreDisplayConnection().validAt"));
    assert!(connect < details);
}

#[test]
fn content_analysis_gate_covers_every_independent_phase() {
    let gate = source_fixture!(include_str!("../../scripts/test_release_source.sh"));
    let selected: std::collections::BTreeSet<_> = gate
        .lines()
        .find_map(|line| line.strip_prefix("JUCE_TEST_REGEX='^("))
        .and_then(|line| line.strip_suffix(")$'"))
        .unwrap()
        .split('|')
        .filter(|name| {
            [
                "kirin_content_analysis_",
                "kirin_au_analysis_",
                "kirin_reaper_analysis_",
            ]
            .iter()
            .any(|prefix| name.starts_with(prefix))
                && name.ends_with("_product")
        })
        .map(str::to_owned)
        .collect();
    let mut expected = std::collections::BTreeSet::new();
    for layout in ["mono", "stereo"] {
        for host in ["content", "au", "reaper"] {
            for scenario in ["missing", "omitted", "included", "zero"] {
                if host == "reaper" && scenario != "missing" {
                    continue;
                }
                for phase in ["linear", "loop", "recovery", "cycle_listen", "cycle_blind"] {
                    if phase.starts_with("cycle_") && (host != "au" || scenario == "included") {
                        continue;
                    }
                    expected.insert(format!(
                        "kirin_{host}_analysis_{layout}_{scenario}_{phase}_product"
                    ));
                    if host == "reaper" {
                        expected.insert(format!(
                            "kirin_{host}_analysis_{layout}_{scenario}_{phase}_jitter_product"
                        ));
                    }
                }
            }
        }
    }
    assert_eq!(
        selected, expected,
        "every host/layout/latency phase must run; no old aggregate entries"
    );
    assert!(gate.contains("KirinAnalysisProductWaitTests"));
    assert!(gate.contains("kirin_analysis_product_wait"));
    assert!(gate.contains("KirinAnalysisProductTimingTests"));
    assert!(gate.contains("kirin_analysis_product_timing"));
    let cmake = source_fixture!(include_str!("../../juce_shell/cmake/AaxAnalysis.cmake"));
    assert!(cmake.contains("include(${CMAKE_CURRENT_LIST_DIR}/ContentAnalysisTests.cmake)"));
    let phases = source_fixture!(include_str!(
        "../../juce_shell/cmake/ContentAnalysisTests.cmake"
    ));
    assert!(phases.contains(
        "COMMAND KirinContentAnalysisProductTests ${layout} ${scenario} ${host} ${phase} ${phase_timeout}"
    ));
    assert!(phases.contains("${phase_timeout} jitter"));
    assert!(phases.contains("PROPERTIES TIMEOUT ${phase_timeout}"));
}
