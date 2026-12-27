#[cfg(test)]
mod tests {
    include!("shell_parity/source_fixtures.rs");
    #[test]
    fn manual_record_controls_match_shipped_post_ui() {
        assert!(MANUAL_RECORD.contains("New project recordings are made in"));
        assert!(MANUAL_RECORD.contains("Find a previously saved file"));
        assert!(MANUAL_RECORD.contains(".kirin"));
        assert!(MANUAL_RECORD.contains("not offer a new recording or repair action"));
        assert!(!MANUAL_RECORD.contains("**Mark**") && !MANUAL_RECORD.contains("**Keep**"));
        assert!(PLUGIN_EDITOR_CPP.contains("menu.addItem (5, \"Stop selected pair\");"));
        assert!(!PLUGIN_EDITOR_CPP.contains("markBtn") && !PLUGIN_EDITOR_CPP.contains("onMark"));
        assert!(
            !PLUGIN_EDITOR_CPP.contains("All Keep") && !PLUGIN_EDITOR_CPP.contains("Start Record")
        );
    }
    #[test]
    fn common_juce_shell_owns_watch_max_for_both_formats_and_roles() {
        assert!(FFI_HEADER.contains("KirinMeasureResult current;"));
        assert!(FFI_HEADER.contains("KirinMeasureResult maximum;"));
        assert!(FFI_HEADER.contains("kirin_hypha_poll_watch_display"));
        assert_eq!(
            count_occurrences(PLUGIN_EDITOR_CPP, "processorRef.pollWatchDisplay (watch)"),
            1,
            "the shared AU/VST3 editor must poll Watch current+MAX through one role-neutral helper"
        );
        assert!(PLUGIN_EDITOR_CPP.contains("observatoryWatchDisplay = watch;"));
        assert!(PLUGIN_EDITOR_CPP.contains("refreshWatchSnapshot();"));
        assert!(!PLUGIN_EDITOR_CPP.contains("watchMaximum"));
        assert!(JUCE_CMAKE.contains("FORMATS ${KIRIN_PLUGIN_FORMATS}"));
        assert!(JUCE_CMAKE.contains("src/PluginEditor.cpp"));
    }

    #[test]
    fn shipped_vst3_and_au_can_optionally_share_the_licensed_kimera_typeface() {
        assert!(HYPHA_THEME_H.contains("usingKimeraTypography"));
        assert!(HYPHA_TYPOGRAPHY_CPP.contains("BinaryData::KMRWaldenburgBook_otf"));
        assert!(HYPHA_UI_CONTRACT_H.contains("kimeraFontFamily = \"KMR Waldenburg Book\""));
        assert!(JUCE_CMAKE.contains("KIRIN_HYPHA_KIMERA_APP_LICENSE_CONFIRMED"));
        assert!(!JUCE_CMAKE.contains("KIRIN_HYPHA_REQUIRE_KIMERA_FONT"));
        assert!(JUCE_CMAKE.contains("src/HyphaTypography.cpp"));
    }

    include!("shell_parity/capture_tests.rs");

    #[test]
    fn shipped_post_pair_selector_has_one_geometry_source() {
        assert!(HYPHA_OBSERVATORY_VIEW_H.contains("connectionBounds() const noexcept"));
        assert!(PLUGIN_EDITOR_CPP
            .contains("auto connection = observatoryView.connectionBounds().reduced (4, 2)"));
        assert!(PLUGIN_EDITOR_CPP.contains(
            "pairDropdown.setBounds (connection.removeFromRight (ui::pairDropdownWidth))"
        ));
        assert!(PLUGIN_EDITOR_CPP.contains("connection.removeFromRight (ui::pairDropdownGap)"));
        assert!(HYPHA_UI_CONTRACT_H.contains("constexpr int pairDropdownWidth = 28;"));
        assert!(HYPHA_UI_CONTRACT_H.contains("constexpr int pairDropdownGap   = 4;"));
        assert_eq!(
            count_occurrences(PLUGIN_EDITOR_CPP, "pairDropdown.setBounds"),
            1
        );
        assert!(!PLUGIN_EDITOR_CPP.contains("connection.removeFromRight (18)"));
        assert!(!PLUGIN_EDITOR_CPP.contains("const int ddW = 22;"));
        assert!(PLUGIN_EDITOR_CPP.contains("menu.setLookAndFeel (&pairMenuLookAndFeel())"));
        // Every popup is TextLookAndFeel's one Kirin Select drawing; the pair menu sets no colours.
        assert!(!PLUGIN_EDITOR_H.contains("juce::PopupMenu::backgroundColourId"));
        assert!(
            source_fixture!(include_str!("../../juce_shell/src/HyphaTextLookAndFeel.h")).contains(
                "setColour (juce::PopupMenu::backgroundColourId, juce::Colours::transparentBlack);"
            )
        );
    }

    #[test]
    fn au_and_vst3_compile_the_same_editor_without_format_specific_ui_branches() {
        assert!(JUCE_CMAKE.contains("set(KIRIN_PLUGIN_FORMATS AU VST3)"));
        assert!(JUCE_CMAKE.contains("\n        src/PluginEditor.cpp\n"));
        assert_eq!(count_occurrences(JUCE_CMAKE, "src/HyphaWidgets.cpp"), 1);
        assert!(JUCE_CMAKE.contains("src/HyphaTextButton.cpp"));
        for forbidden in [
            "JucePlugin_Build_AU",
            "JucePlugin_Build_VST3",
            "JucePlugin_Build_AUv3",
        ] {
            assert!(
                !PLUGIN_EDITOR_CPP.contains(forbidden)
                    && !PLUGIN_EDITOR_H.contains(forbidden)
                    && !HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains(forbidden),
                "format-specific UI branch can make AU and VST3 visually diverge: {forbidden}"
            );
        }
    }

    #[test]
    fn guide_transport_is_compiled_into_both_roles_and_projected_by_the_parent_shell() {
        assert!(JUCE_PLUGIN_CONFIG.contains("#define KIRIN_HYPHA_PRE_DISPLAY 0"));
        assert!(JUCE_PLUGIN_CONFIG.contains("#define KIRIN_HYPHA_GUIDE_TRANSPORT 0"));
        assert_eq!(
            count_occurrences(JUCE_CMAKE, "src/pre_display/PreDisplayController.cpp"),
            2
        );
        assert_eq!(
            count_occurrences(
                JUCE_CMAKE,
                "src/pre_display/PreDisplayControllerConnection.cpp"
            ),
            2
        );
        for source in [
            "PreDisplayPresence.cpp",
            "PreDisplayProjection.cpp",
            "PreDisplayRepository.cpp",
            "PreDisplayTransport.cpp",
        ] {
            assert_eq!(count_occurrences(JUCE_CMAKE, source), 2, "{source}");
        }
        for source in ["PreDisplayProtocol.cpp", "PreDisplayProtocolTime.cpp"] {
            assert_eq!(
                count_occurrences(JUCE_CMAKE, source),
                3,
                "{source} is shared by both roles and the CAPTURE receipt contract test"
            );
        }
        assert!(JUCE_CMAKE.contains("if(\"${TARGET}\" STREQUAL \"KirinHyphaPRE\")"));
        assert!(JUCE_CMAKE.contains("KIRIN_HYPHA_PRE_DISPLAY=1"));
        assert!(JUCE_CMAKE.contains("KIRIN_HYPHA_PRE_DISPLAY=0"));
        assert!(JUCE_CMAKE.contains("KIRIN_HYPHA_GUIDE_TRANSPORT=1"));
        assert!(PLUGIN_PROCESSOR_H.contains("#if KIRIN_HYPHA_GUIDE_TRANSPORT"));
        assert!(PLUGIN_PROCESSOR_CPP.contains("#if KIRIN_HYPHA_GUIDE_TRANSPORT"));
        assert!(PRE_DISPLAY_PROTOCOL_TIME_CPP.contains("bool canonicalIsoInstant"));
        assert!(!PRE_DISPLAY_PROTOCOL_CPP.contains("bool canonicalIsoInstant"));
        assert!(
            JUCE_CMAKE.contains("target_link_libraries(${TARGET} PRIVATE juce::juce_cryptography)")
        );
        assert!(!PLUGIN_EDITOR_H.contains("guideConnectButton"));
        assert!(PLUGIN_EDITOR_OBSERVATORY_CPP.contains("pendingPreDisplayConnection"));
        assert!(PLUGIN_EDITOR_OBSERVATORY_CPP.contains("preDisplaySnapshot"));
        assert!(
            PLUGIN_EDITOR_OBSERVATORY_CPP.contains("display.sectionActive || display.cueActive")
        );
        assert!(PLUGIN_EDITOR_OBSERVATORY_CPP.contains("observatoryView.setGuide"));
        let callback = cpp_body(
            PLUGIN_PROCESSOR_CPP,
            "void KirinHyphaProcessorBase::processBlock",
        );
        assert_eq!(
            count_occurrences(callback, "preDisplayClock.publish"),
            1,
            "the audio callback is the only advancing PRE display clock writer"
        );
        assert_eq!(
            count_occurrences(PLUGIN_PROCESSOR_CPP, "preDisplayClock.publish"),
            2
        );
        assert!(PLUGIN_PROCESSOR_CPP.contains(
            "preDisplayClock.publish (0, 0.0, 0, false, hypha::pre_display::ClockSource::unknown)"
        ));

        assert!(!HYPHA_UI_CONTRACT_H.contains("struct EditorLayout"));
        assert!(PRE_DISPLAY_REPOSITORY_CPP
            .contains(".getChildFile (\"active\").getChildFile (\"kirin_os.json\")"));
        for source in [
            PRE_DISPLAY_CONTROLLER_CPP,
            PRE_DISPLAY_CONTROLLER_CONNECTION_CPP,
            PRE_DISPLAY_REPOSITORY_CPP,
            PRE_DISPLAY_PROTOCOL_CPP,
            PRE_DISPLAY_PROTOCOL_TIME_CPP,
            PRE_DISPLAY_TRANSPORT_CPP,
        ] {
            assert!(!source.contains("TRACE"));
        }
        assert!(PRE_DISPLAY_CONTROLLER_CPP.lines().count() < 200);
        assert!(PRE_DISPLAY_CONTROLLER_CONNECTION_CPP.lines().count() < 200);
        assert!(PRE_DISPLAY_CONTROLLER_CPP.contains("stopThread (-1)"));
        assert!(!PRE_DISPLAY_CONTROLLER_CPP.contains("stopThread (2'000)"));
        assert!(PRE_DISPLAY_TRANSPORT_CPP.contains("juce::File::windowsLocalAppData"));
        assert!(!PRE_DISPLAY_TRANSPORT_CPP.contains("juce::File::userApplicationDataDirectory"));
        assert!(PRE_DISPLAY_CONTROLLER_CPP.contains("root.getFullPathName().isEmpty()"));
        assert!(PRE_DISPLAY_CONTROLLER_CPP.contains("writeAcknowledgement"));
        assert!(!PLUGIN_EDITOR_CPP.contains("preDisplayPrimaryLabel.setAlpha"));
        assert!(!PLUGIN_EDITOR_CPP.contains("preDisplayDetailLabel.setAlpha"));
        for forbidden in ["juce::JSON::parse", "juce::SHA256", "kirin_os.clear.json"] {
            assert!(!PRE_DISPLAY_CONTROLLER_CPP.contains(forbidden));
        }
    }

    #[test]
    fn pre_display_explicit_clear_precedes_active_pointer_recovery() {
        let clear = PRE_DISPLAY_REPOSITORY_CPP
            .find("kirin_os.clear.json")
            .expect("group clear authority must be read");
        let pointer = PRE_DISPLAY_REPOSITORY_CPP
            .find("kirin_os.json")
            .expect("active pointer must be read");
        assert!(
            clear < pointer,
            "explicit clear must be resolved before any active pointer"
        );
        assert!(PRE_DISPLAY_REPOSITORY_CPP.contains("retainedGuide = {};"));
    }

    #[test]
    fn record_state_controls_the_post_footer() {
        let body = cpp_body(PLUGIN_EDITOR_CPP, "void KirinHyphaEditor::updatePost()");
        assert!(body.contains("observatoryView.setRecordActive (recording);"));
        assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains(
            "stopButton.setVisible (role == Role::post && recordActive && ! captureFrame"
        ));
        assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains("&& ! measurementOnlySurround);"));
    }

    #[test]
    fn common_vst3_preserves_legacy_component_ids_and_state() {
        for word in [
            "0x4B697269",
            "0x6E487970",
            "0x68615052",
            "0x45763031",
            "0x6861504F",
            "0x53547631",
        ] {
            assert!(JUCE_CMAKE.contains(word), "missing VST3 UID word {word}");
        }
        assert!(FFI_HEADER.contains("KirinLegacyNihState"));
        assert!(FFI_HEADER.contains("kirin_hypha_decode_legacy_nih_state"));
        assert!(FFI_HEADER.contains("kirin_hypha_restore_pair_candidate"));
        assert!(FFI_HEADER.contains("kirin_hypha_get_paired_pre_locator"));
        assert!(PLUGIN_PROCESSOR_CPP.contains("kirin_hypha_decode_legacy_nih_state"));
        assert!(PLUGIN_PROCESSOR_CPP
            .contains("xml.setAttribute (\"paired_pre_instance_id\", persistPairInstanceId)"));
        assert!(PLUGIN_PROCESSOR_CPP.contains(
            "restoredPairInstanceId = xml->getStringAttribute (\"paired_pre_instance_id\")"
        ));
        assert!(PLUGIN_PROCESSOR_CPP
            .contains("xml.setAttribute (\"paired_pre_project_hash\", persistPairProjectHash)"));
        assert!(PLUGIN_PROCESSOR_CPP.contains(
            "restoredPairProjectHash = xml->getStringAttribute (\"paired_pre_project_hash\")"
        ));
        assert!(PLUGIN_PROCESSOR_CPP
            .contains("pairedPreLocator (livePairProjectHash, livePairInstanceId)"));
        assert!(PLUGIN_PROCESSOR_PAIRING_CPP.contains("kirin_hypha_restore_pair_candidate_v2 ("));
    }

    #[test]
    fn juce_default_build_refreshes_rust_ffi_before_link() {
        let (paths, branches) = RUST_ARCHIVE_CMAKE
            .split_once("\nif(KIRIN_HYPHA_U07Q)")
            .expect("normalise paths before selecting the archive");
        assert!(paths.contains("cmake_path(ABSOLUTE_PATH _KIRIN_FFI_SELECTED_PATH NORMALIZE"));
        assert!(paths.contains("cmake_path(ABSOLUTE_PATH _KIRIN_FFI_DEFAULT_PATH NORMALIZE"));
        let product = between(
            branches,
            "\nelseif(\"${_KIRIN_FFI_SELECTED_ABS}\" STREQUAL \"${_KIRIN_FFI_DEFAULT_ABS}\")",
            "\nendif()",
        );
        assert!(product.contains("add_custom_target(KirinHyphaRustFFI"));
        assert!(product.contains("build --release -p kirin_hypha_ffi --locked"));
        assert!(product.contains("BYPRODUCTS ${KIRIN_FFI_LIB}"));
        let before_link = between(
            JUCE_CMAKE,
            "include(cmake/RustArchive.cmake)",
            "target_link_libraries(${TARGET} PRIVATE ${KIRIN_FFI_LIB}",
        );
        assert!(before_link.contains("add_dependencies(${TARGET} KirinHyphaRustFFI)"));
    }

    #[test]
    fn record_controls_are_owned_by_the_menu_and_observatory_footer() {
        assert!(PLUGIN_EDITOR_CPP.contains("menu.addSectionHeader (\"Record\")"));
        assert!(PLUGIN_EDITOR_CPP.contains("processorRef.stopPair();"));
        assert!(PLUGIN_EDITOR_CPP.contains("processorRef.stopAll();"));
        assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains(
            "stopButton.setVisible (role == Role::post && recordActive && ! captureFrame"
        ));
        assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains("&& ! measurementOnlySurround);"));
        assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains(
            "unavailable::set (localBlindButton, ! recordActive, \"Finish Record before PRE / POST Blind\");"
        ));
    }

    #[test]
    fn candidate_menu_enumerates_pre_candidates_independent_of_current_pair() {
        let candidate_start = "void KirinHyphaEditor::showCandidateMenu()";
        let operations_start = "void KirinHyphaEditor::showOperationsMenu (";
        let operations_end = "void KirinHyphaEditor::handleOperationsMenu";
        let body = between(PLUGIN_EDITOR_CPP, candidate_start, operations_start);
        let operations = between(PLUGIN_EDITOR_CPP, operations_start, operations_end);
        for required in [
            "const auto cands = processorRef.enumeratePreCandidatesForMenu (&preComplete);",
            "const auto claims = processorRef.enumeratePostPairClaims (&claimsComplete);",
            // H752-B: an incomplete list never offers or ticks a choice.
            "const bool choicesComplete = preComplete && claimsComplete;",
            "const juce::String currentPreInstanceId = resolvedOwnPreInstanceId (",
            "ownInstanceId, processorRef.pairedPreInstanceId(), claims);",
            "const bool selected = currentPreInstanceId.isNotEmpty()",
            "c.instanceId == currentPreInstanceId",
            "const bool inUse = claimIndex.claimed",
            "labelIndex.label (c, false, &fullDetails)",
            "labelEnabled.add (choicesComplete && ! inUse);",
            "labelChecked.add (choicesComplete && selected && ! inUse);",
            "menu.addSectionHeader (\"PRE connection\");",
            "menu.addItem (3, \"No available PRE\", false, false);",
            "! pairLocked && labelEnabled[i], labelChecked[i]",
            "const juce::String prefix = inUse ? juce::String (\"In use by another POST: \")",
            ": hypha::i18n::tr (\"Availability unconfirmed: \");",
            "labels.add (prefix + shown);",
        ] {
            assert!(body.contains(required), "candidate menu missing {required}");
        }
        let labels = source_fixture!(include_str!("../../juce_shell/src/HyphaPairLabels.h"));
        assert!(
            labels.contains("if (other.instanceId == candidate.instanceId) shownNumber = equal;")
                && labels.contains("const bool numbered = equal > 1 && shownNumber > 0;")
                && labels.contains("if (numbered) label += \" (#\"")
                && labels
                    .contains("other.instanceId != id && other.instanceId.startsWith (shortId)")
                && labels.contains("label += \" / ID \" + id.substring (0, length);"),
            "same-named PREs need a list number tied to the exact instance id"
        );
        assert!(!body.contains("c.name == currentPairName"));
        assert!(
            operations.contains("menu.addItem (2, \"All Stop: active POSTs\");"),
            "operations menu missing All Stop"
        );
        assert!(!body.contains("No candidates"));
        assert!(!body.contains("pairNonEmpty"));
    }

    #[test]
    fn juce_candidate_menu_owns_async_state_and_lifetimes() {
        let body = between(
            PLUGIN_EDITOR_CPP,
            "void KirinHyphaEditor::showCandidateMenu()",
            "void KirinHyphaEditor::handleCandidateMenu",
        );
        assert!(body.contains(".withDeletionCheck (*this)"));
        assert!(body.contains("juce::Component::SafePointer<KirinHyphaEditor> safeThis (this);"));
        assert!(
            body.contains("[safeThis, candidates = cands, choicesComplete, ticket] (int result)")
        );
        assert!(
            body.find("ticket != safeThis->processorRef.restoreOrPairTicket()")
                .unwrap()
                < body
                    .find("safeThis->handleCandidateMenu (result, candidates);")
                    .unwrap()
        );
        assert!(body.contains("safeThis->handleCandidateMenu (result, candidates);"));
        // One function-static look, owned by the shared popup header and handed out by the editor.
        let look = cpp_body(PLUGIN_EDITOR_CPP, "KirinHyphaEditor::pairMenuLookAndFeel()");
        assert!(look.contains("return hypha::kirin_popup::appearance();"));
        assert!(KIRIN_POPUP_MENU_H.contains("static LookAndFeel lookAndFeel;"));
        assert!(KIRIN_POPUP_MENU_H.contains(".withDeletionCheck (lifetime)"));
        assert!(PLUGIN_EDITOR_H.contains("static PairMenuLookAndFeel& pairMenuLookAndFeel();"));
        assert!(!PLUGIN_EDITOR_H.contains("PairMenuLookAndFeel lookAndFeel;"));
        assert!(!PLUGIN_EDITOR_H.contains("PairMenuLookAndFeel       pairMenuLookAndFeel"));
        assert!(!PLUGIN_EDITOR_H.contains("menuCandidates;"));
    }

    #[test]
    fn candidate_selection_commits_exact_instance_and_updates_display_field() {
        let body = cpp_body(
            PLUGIN_EDITOR_CPP,
            "void KirinHyphaEditor::handleCandidateMenu (",
        );

        assert!(body.contains("return item.instanceId == candidate.instanceId;"));
        assert!(body.contains("claimedByOtherPost (*chosen,"));
        assert!(body.contains("processorRef.setPairCandidate (chosen->instanceId, name)"));
        assert!(
            body.find("chosen == current.end()").unwrap()
                < body
                    .find("processorRef.setPairCandidate (chosen->instanceId, name)")
                    .unwrap()
        );
        assert!(body.contains("nameField.setModelName (processorRef.pairDisplayName());"));
        assert!(PLUGIN_PROCESSOR_PAIRING_CPP.contains("persistPairInstanceId.substring (0, 8)"));
    }

    #[test]
    fn juce_entitlement_refresh_is_user_driven_and_never_a_periodic_disk_poll() {
        assert!(
            PLUGIN_PROCESSOR_CPP.contains("const int observed = (int) kirin_hypha_load_license();")
        );
        assert!(PLUGIN_PROCESSOR_CPP
            .contains("void KirinHyphaProcessorBase::refreshLicenseForUserAction()"));
        assert!(PLUGIN_PROCESSOR_CPP.contains("refreshLicenseForUserAction();"));
        assert!(!PLUGIN_PROCESSOR_CPP.contains("licenseRefreshTicks"));
        let timer = cpp_body(
            PLUGIN_PROCESSOR_CPP,
            "void KirinHyphaProcessorBase::timerCallback()",
        );
        assert!(!timer.contains("kirin_hypha_load_license"));
        assert!(PLUGIN_PROCESSOR_CPP
            .contains("cachedLicenseCode.store (observed, std::memory_order_release);"));
        assert!(PLUGIN_PROCESSOR_CPP
            .contains("kirin_hypha_set_license (hyphaHandle, (uint8_t) observed);"));
        assert!(
            !PLUGIN_PROCESSOR_CPP.contains("observed == 2"),
            "Unknown entitlement must revoke cached OS access instead of falling back"
        );
        assert!(PLUGIN_PROCESSOR_CPP
            .contains("cachedLicenseCode.load (std::memory_order_acquire) == 0"));
        assert!(!PLUGIN_EDITOR_CPP.contains("Record requires Kirin OS license"));
        let capture = source_fixture!(include_str!("../../juce_shell/src/PluginEditorCapture.cpp"));
        assert!(capture.contains("Attach to Work - Kirin OS required"));
        assert!(capture.contains("osOwned && guideAvailable"));
    }

    #[test]
    fn juce_prepare_to_play_reuses_record_engine_for_same_format() {
        // B-961: the decision moved into kirin::decidePrepare and compares roles, not a count.
        let entry = cpp_body(PLUGIN_PROCESSOR_CPP, "::prepareToPlay (double sampleRate");
        assert!(entry.contains("prepareEngineForHost (sampleRate, samplesPerBlock);"));
        let body = cpp_body(
            PLUGIN_PROCESSOR_CPP,
            "::prepareEngineForHost (double sampleRate",
        );
        assert!(body.contains("kirin::decidePrepare (hyphaHandle != nullptr,"));
        assert!(body.contains("kirin_hypha_is_recording (hyphaHandle)"));
        assert_same_format_reuse(body);
        assert!(
            body.contains("heldFormat.hold (sampleRate, samplesPerBlock);"),
            "an incompatible reprepare during Record must be held, not forgotten"
        );
        // B-964: our own re-prepare has no host suspension, so it takes the callback lock.
        let apply = cpp_body(PLUGIN_PROCESSOR_CPP, "::applyHeldFormatIfRecordReleased");
        let prepared = apply
            .find("prepareIngressScratch (plan.interleaved")
            .unwrap();
        let lock = apply.find("ScopedLock fence (getCallbackLock())").unwrap();
        let apply_engine = apply.find("prepareEngineForHost (plan.request.sampleRate, plan.request.maxBlockFrames, &plan);").unwrap();
        assert!(prepared < lock && lock < apply_engine);
        assert!(apply[lock..apply_engine].contains("ScopedTryLock owner (handleLock)"));
        assert!(apply[lock..apply_engine].contains("liveCompare.formatGeneration.load"));
        assert!(apply[lock..apply_engine].contains("kirin_hypha_is_recording (hyphaHandle)"));
        let reuse = body.find("PrepareAction::reuse").expect("reuse gate");
        let destroy = body.find("kirin_hypha_destroy").expect("destroy path");
        assert!(reuse < destroy, "reuse gate must precede any destroy path");
    }

    fn assert_same_format_reuse(body: &str) {
        let branch = body
            .split_once("case kirin::PrepareAction::reuse:")
            .unwrap()
            .1
            .split_once("case kirin::PrepareAction::holdForRecord:")
            .unwrap()
            .0;
        assert!(branch.trim_end().ends_with("return;"));
        for destructive in [
            "kirin_hypha_destroy",
            "createEngineForRoles",
            "engineDestroyed",
            "engines.replace",
            "hyphaHandle =",
            "preparedFormat =",
            "preparedFormat.reset",
        ] {
            assert!(
                !branch.contains(destructive),
                "reuse must not replace the engine: {destructive}"
            );
        }
    }

    #[test]
    fn reuse_guard_rejects_an_engine_destroy_before_return() {
        for action in [
            "kirin_hypha_destroy(handle);",
            "createEngineForRoles(roles);",
        ] {
            let bad = format!("case kirin::PrepareAction::reuse: {action} return; case kirin::PrepareAction::holdForRecord:");
            assert!(std::panic::catch_unwind(|| assert_same_format_reuse(&bad)).is_err());
        }
        assert_same_format_reuse("case kirin::PrepareAction::reuse: heldFormat.release(); return; case kirin::PrepareAction::holdForRecord:");
    }

    include!("shell_parity/runtime_tests.rs");
}
