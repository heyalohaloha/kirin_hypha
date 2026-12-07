#[cfg(test)]
mod tests {
    include!("shell_parity/source_fixtures.rs");
    #[test]
    fn manual_record_controls_match_shipped_post_ui() {
        let record_mode = MANUAL_RECORD
            .split("\n## ")
            .find(|section| section.starts_with("Record mode (Kirin OS required)\n"))
            .expect("manual Record mode section");
        assert!(MANUAL_RECORD.contains("does not start new **Keep** or **All Keep** sessions"));
        assert!(!record_mode.contains("MENU → Keep → Keep selected pair"));
        assert!(record_mode.contains("earlier version is still\nrunning a session"));
        assert!(record_mode.contains("**STOP** in the footer or **MENU → Stop selected pair**"));
        assert!(
            !MANUAL_RECORD.contains("**Mark**"),
            "the manual must not advertise a Mark control absent from the shipping UI"
        );
        assert!(PLUGIN_EDITOR_CPP.contains("keepActive || hypha::keep_release::newStartsEnabled()"));
        assert!(PLUGIN_EDITOR_CPP.contains(
            "if (keepActive)\n        {\n            menu.addItem (5, \"Stop selected pair\""
        ));
        assert!(PLUGIN_EDITOR_CPP.contains(
            "else\n        {\n            menu.addItem (4, osOwned ? \"Keep selected pair\""
        ));
        assert!(!PLUGIN_EDITOR_CPP.contains("markBtn"));
        assert!(!PLUGIN_EDITOR_CPP.contains("onMark"));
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
            include_str!("../../juce_shell/src/HyphaTextLookAndFeel.h").contains(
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
        assert_eq!(
            count_occurrences(PLUGIN_PROCESSOR_CPP, "preDisplayClock.publish"),
            1,
            "the audio callback is the only PRE display clock writer"
        );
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
    fn keep_preparing_and_armed_are_visible_and_stoppable_before_record_ack() {
        let body = cpp_body(PLUGIN_EDITOR_CPP, "void KirinHyphaEditor::updatePost()");
        assert!(FFI_HEADER.contains("#define KIRIN_KEEP_PHASE_IDLE 0u"));
        assert!(FFI_HEADER.contains("#define KIRIN_KEEP_PHASE_PREPARING 1u"));
        assert!(FFI_HEADER.contains("#define KIRIN_KEEP_PHASE_ARMED 2u"));
        assert!(FFI_HEADER.contains("uint8_t kirin_hypha_keep_phase(KirinHypha* handle);"));
        assert!(PLUGIN_PROCESSOR_CPP.contains("kirin_hypha_keep_phase (hyphaHandle)"));
        // 2026-10-31: a Keep that waits for PRE also shows the Stop that cancels it.
        assert!(body.contains(
            "const bool keepActive = recording || preparing || armed || keepPreWaitSince > 0.0;"
        ));
        assert!(body.contains("\"Preparing pairs...\""));
        assert!(body.contains("\"Ready to bounce\""));
        assert!(body.contains("observatoryView.setKeepActive (keepActive);"));
        assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP
            .contains("stopButton.setVisible (role == Role::post && keepActive && ! captureFrame"));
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
        assert!(JUCE_CMAKE.contains("add_custom_target(KirinHyphaRustFFI"));
        assert!(JUCE_CMAKE.contains("build --release -p kirin_hypha_ffi --locked"));
        assert!(JUCE_CMAKE.contains("BYPRODUCTS ${KIRIN_FFI_LIB}"));
        assert!(JUCE_CMAKE.contains("add_dependencies(${TARGET} KirinHyphaRustFFI)"));
        assert!(JUCE_CMAKE.contains("cmake_path(ABSOLUTE_PATH _KIRIN_FFI_SELECTED_PATH NORMALIZE"));
        assert!(JUCE_CMAKE.contains("cmake_path(ABSOLUTE_PATH _KIRIN_FFI_DEFAULT_PATH NORMALIZE"));
        assert!(JUCE_CMAKE
            .contains("if(\"${_KIRIN_FFI_SELECTED_ABS}\" STREQUAL \"${_KIRIN_FFI_DEFAULT_ABS}\")"));
    }

    #[test]
    fn keep_controls_are_owned_by_the_menu_and_observatory_footer() {
        assert!(PLUGIN_EDITOR_CPP.contains("menu.addSectionHeader (\"Keep\")"));
        // Without Kirin OS the greyed item says why (2026-11-11).
        assert!(PLUGIN_EDITOR_CPP.contains(
            "menu.addItem (4, osOwned ? \"Keep selected pair\" : \"Keep selected pair: Kirin OS required\", osOwned)"
        ));
        let handle = between(
            PLUGIN_EDITOR_CPP,
            "void KirinHyphaEditor::handleCandidateMenu",
            "if (result == 1)",
        );
        assert!(handle
            .contains("result == 4 && processorRef.pairStatus() == KIRIN_PAIR_STATUS_UNPAIRED"));
        assert!(handle.contains("showToast (hypha::pair_labels::choose)"));
        assert!(handle.contains("showCandidateMenu()"));
        assert!(PLUGIN_EDITOR_CPP.contains("processorRef.keepPair (keepPreWaitTicket)"));
        assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP
            .contains("stopButton.setVisible (role == Role::post && keepActive && ! captureFrame"));
        assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains("&& ! measurementOnlySurround);"));
        assert!(HYPHA_OBSERVATORY_VIEW_FOOTER_CPP.contains(
            "unavailable::set (localBlindButton, ! keepActive, \"Finish Keep / Record before PRE / POST Blind\");"
        ));
    }

    #[test]
    fn candidate_menu_enumerates_pre_candidates_independent_of_current_pair() {
        let candidate_start = "void KirinHyphaEditor::showCandidateMenu()";
        let operations_start = "void KirinHyphaEditor::showOperationsMenu()";
        let operations_end = "void KirinHyphaEditor::handleOperationsMenu";
        let body = between(PLUGIN_EDITOR_CPP, candidate_start, operations_start);
        let operations = between(PLUGIN_EDITOR_CPP, operations_start, operations_end);
        for required in [
            "const auto cands = processorRef.enumeratePreCandidatesForMenu();",
            "const auto claims = processorRef.enumeratePostPairClaims();",
            "const juce::String currentPreInstanceId = resolvedOwnPreInstanceId (",
            "ownInstanceId, processorRef.pairedPreInstanceId(), claims);",
            "const bool selected = currentPreInstanceId.isNotEmpty()",
            "c.instanceId == currentPreInstanceId",
            "const bool inUse = claimedByOtherPost",
            "hypha::pair_labels::menuLabel (cands, c)",
            "labelEnabled.add (! inUse);",
            "labelChecked.add (selected && ! inUse);",
            "menu.addSectionHeader (\"PRE connection\");",
            "menu.addItem (3, \"No available PRE\", false, false);",
            "! pairLocked && labelEnabled[i], labelChecked[i]",
            "labels.add ((inUse ? \"In use by another POST: \" : hypha::pair_labels::menuPrefix) + shown);",
        ] {
            assert!(body.contains(required), "candidate menu missing {required}");
        }
        assert!(
            include_str!("../../juce_shell/src/HyphaPairLabels.h").contains("duplicates > 1")
                && include_str!("../../juce_shell/src/HyphaPairLabels.h")
                    .contains("candidate.instanceId.substring (0, 8)"),
            "unnamed PREs must remain independently selectable by an exact-id fallback label"
        );
        assert!(!body.contains("c.name == currentPairName"));
        for required in [
            "const int nReady = processorRef.keepReadyCount();",
            "processorRef.keepPhase() != (int) KIRIN_KEEP_PHASE_IDLE",
            "const bool osOwned = processorRef.licenseIsOs();",
            "osOwned && nReady >= 1",
            "All Keep: Kirin OS required",
            "menu.addItem (2, \"All Stop: active POSTs\");",
        ] {
            assert!(
                operations.contains(required),
                "operations menu missing {required}"
            );
        }
        assert!(!operations.contains("All Keep ("));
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
        assert!(body.contains("[safeThis, candidates = cands] (int result)"));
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

        assert!(body.contains("processorRef.setPairCandidate (candidate.instanceId, name)"));
        assert!(body.contains("nameField.setModelName (processorRef.pairDisplayName());"));
        assert!(PLUGIN_PROCESSOR_PAIRING_CPP.contains("persistPairInstanceId.substring (0, 8)"));
    }

    #[test]
    fn juce_keep_does_not_pre_reject_at_twelve_reservations() {
        let menu_body = cpp_body(
            PLUGIN_EDITOR_CPP,
            "void KirinHyphaEditor::handleCandidateMenu (",
        );
        let keep_menu = between(menu_body, "else if (result == 4)", "else if (result == 5)");
        assert!(keep_menu.contains("requestKeepPair (false)"));
        // 2026-10-31: the menu Keep goes through requestKeepPair, which may wait for a paired PRE.
        let keep_body = cpp_body(
            PLUGIN_EDITOR_CPP,
            "void KirinHyphaEditor::requestKeepPair (",
        );

        assert!(
            !keep_body.contains("recordExclusionConflict()"),
            "JUCE Keep must not pre-check the 12-cap; FFI reserve->count>MAX is authoritative"
        );
        // 2026-11-11: the press carries the pair ticket; a stale ticket starts nothing.
        assert!(keep_body.contains("processorRef.keepPair (keepPreWaitTicket)"));
        assert!(
            keep_body.contains("processorRef.recordErrorMessage()"),
            "Keep failure must surface the FFI cap/error message instead of falling through to No PRE"
        );
    }

    #[test]
    fn juce_all_keep_uses_authoritative_engine_result() {
        let body = cpp_body(
            PLUGIN_EDITOR_CPP,
            "void KirinHyphaEditor::handleCandidateMenu (",
        );
        let all_keep_menu = between(body, "if (result == 1)", "else if (result == 2)");
        // 2026-11-11: the menu All Keep goes through requestKeepAll, which carries the pair ticket.
        assert!(all_keep_menu.contains("requestKeepAll ({})"));
        assert!(
            !all_keep_menu.contains("recordExclusionConflict()"),
            "All Keep must not pre-check the 12-cap before the engine has resolved same-pair reservations"
        );
        let all_keep_body = cpp_body(PLUGIN_EDITOR_CPP, "void KirinHyphaEditor::requestKeepAll (");
        assert!(
            !all_keep_body.contains("recordExclusionConflict()"),
            "All Keep must not pre-check the 12-cap before the engine has resolved same-pair reservations"
        );
        assert!(all_keep_body.contains("processorRef.pairWaitSnapshot()"));
        assert!(all_keep_body.contains("processorRef.keepAll (pair.ticket, resume)"));
        assert!(
            all_keep_body.contains("processorRef.recordErrorMessage()"),
            "All Keep cap failure must use the FFI record_error_message"
        );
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
        assert!(PLUGIN_EDITOR_CPP.contains("Record requires Kirin OS license"));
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
        assert!(
            body.contains("case kirin::PrepareAction::reuse:\n            return;"),
            "same-format reprepare must not destroy the Rust engine or Record state"
        );
        assert!(
            body.contains("heldFormat.hold (sampleRate, samplesPerBlock);"),
            "an incompatible reprepare during Record must be held, not forgotten"
        );
        // B-964: our own re-prepare has no host suspension, so it takes the callback lock.
        let apply = cpp_body(PLUGIN_PROCESSOR_CPP, "::applyHeldFormatIfRecordReleased");
        let lock = apply
            .find("ScopedLock audioCallback (getCallbackLock())")
            .expect("callback lock");
        let apply_engine = apply
            .find("prepareEngineForHost (sampleRate, blockFrames);")
            .expect("deferred reprepare");
        assert!(
            lock < apply_engine,
            "the callback lock must cover deferred reprepare"
        );
        let reuse = body.find("PrepareAction::reuse").expect("reuse gate");
        let destroy = body.find("kirin_hypha_destroy").expect("destroy path");
        assert!(reuse < destroy, "reuse gate must precede any destroy path");
    }

    #[test]
    fn juce_release_resources_keeps_engine_alive_without_stop_authority() {
        let body = between(
            PLUGIN_PROCESSOR_CPP,
            "void KirinHyphaProcessorBase::releaseResources()",
            "bool KirinHyphaProcessorBase::isBusesLayoutSupported",
        );

        assert!(
            !body.contains("kirin_hypha_destroy"),
            "releaseResources can be called around offline bounce and must not destroy the engine"
        );
        assert!(
            !body.contains("stopPair()") && !body.contains("kirin_hypha_stop"),
            "releaseResources is host lifecycle, not Record Stop authority"
        );
        assert!(body.contains("offline bounce/freeze"));
    }

    include!("shell_parity/runtime_tests.rs");
}
