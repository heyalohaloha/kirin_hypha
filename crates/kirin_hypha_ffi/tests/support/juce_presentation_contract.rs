use super::{read_repo, slice_between};

fn without_juce_debug_blocks(source: &str) -> String {
    let mut depth = 0usize;
    let mut shipped = String::new();
    for line in source.lines() {
        let directive = line.trim();
        if directive == "#if JUCE_DEBUG" {
            depth += 1;
        } else if directive == "#endif" && depth > 0 {
            depth -= 1;
        } else if depth == 0 {
            shipped.push_str(line);
            shipped.push('\n');
        }
    }
    shipped
}

#[test]
fn shipped_au_and_vst3_compile_the_same_editor_processor_and_control_contract() {
    let ffi_header = read_repo("crates/kirin_hypha_ffi/include/kirin_hypha_ffi.h")
        + &read_repo("crates/kirin_hypha_ffi/include/kirin_hypha_spectrum_mid_side_ffi.h");
    for symbol in [
        "kirin_hypha_select_pair_candidate",
        "kirin_hypha_pair_status",
        "kirin_hypha_get_paired_pre_instance_id",
        "kirin_hypha_drain_keep_action_notice",
        "kirin_hypha_poll_record_display",
        "kirin_hypha_poll_spectrum_batch",
        "kirin_hypha_set_mid_side_spectrum_visible",
        "kirin_hypha_poll_mid_side_spectrum",
    ] {
        assert!(ffi_header.contains(symbol), "FFI must expose {symbol}");
    }
    let juce_editor = read_repo("juce_shell/src/PluginEditor.cpp")
        + &read_repo("juce_shell/src/PluginEditorObservatory.cpp")
        + &read_repo("juce_shell/src/PluginEditorObservatoryPairHelpers.h")
        + &read_repo("juce_shell/src/PluginEditorMeter.cpp")
        + &read_repo("juce_shell/src/PluginEditorAnalysis.cpp");
    let observatory_metrics = read_repo("juce_shell/src/HyphaObservatoryMetrics.cpp");
    for text in ["PAIR —", "PAIR ◌", "PAIR ●"] {
        assert!(
            juce_editor.contains(text),
            "common JUCE shell missing {text}"
        );
    }
    assert!(juce_editor.contains("unpackEditorSize"));
    assert!(juce_editor
        .contains("applyObservedEditorSize (storedSizeStamp, { initialWidth, initialHeight })"));
    assert!(juce_editor.contains("observatoryView.setBounds (scaleRoot.getLocalBounds())"));
    assert!(juce_editor.contains("observatoryView.connectionBounds()"));
    assert!(juce_editor.contains("observatoryView.bodyBounds()"));
    assert!(observatory_metrics.contains("typography::TextRole::metricLabel"));
    assert!(observatory_metrics.contains("typography::TextRole::primaryValue"));
    assert!(observatory_metrics.contains("typography::TextRole::unit"));
    assert!(juce_editor.contains("setObservatoryFrame (frame, frameAvailable)"));
    assert!(juce_editor.contains("menu.addSectionHeader"));
    assert!(juce_editor.contains("withMinimumWidth (ui::pairMenuMinimumWidth)"));
    assert!(juce_editor.contains("withMaximumNumColumns (ui::pairMenuMaximumColumns)"));
    assert!(juce_editor.contains("withStandardItemHeight (ui::pairMenuItemHeight)"));
    assert!(juce_editor.contains("updateFeedback (now, now < bannerUntil, status)"));
    assert!(!juce_editor.contains("bannerLabel"));
    assert!(!juce_editor.contains("toastLabel"));
    assert!(!juce_editor.contains("recordErrorLabel"));
    assert!(
        juce_editor.contains("ui::preTitle : ui::postTitle")
            || juce_editor.contains("ui::postTitle : ui::preTitle")
    );
    assert!(!juce_editor.contains("setSize (300, 200)"));
    let observatory = read_repo("juce_shell/src/HyphaObservatoryContract.h");
    for required in [
        "enum class Domain",
        "    level,",
        "    time,",
        "    frequency,",
        "    space,",
        "enum class ObservationTarget",
        "    absolute,",
        "    delta,",
    ] {
        assert!(
            observatory.contains(required),
            "Observatory contract missing {required}"
        );
    }
    let observatory_resize = read_repo("juce_shell/src/HyphaObservatoryResizeContract.h");
    assert!(observatory_resize.contains("std::array<SizePreset, 5>"));
    assert!(observatory_resize.contains("validEditorSize"));
    let ui_contract = read_repo("juce_shell/src/HyphaUiContract.h");
    for required in [
        "constexpr int editorWidth  = 300",
        "constexpr int editorHeight = 200",
        "constexpr int pairMenuItemHeight     = 28",
        "constexpr int pairMenuMinimumWidth   = editorWidth",
        "constexpr int pairMenuMaximumColumns = 1",
    ] {
        assert!(
            ui_contract.contains(required),
            "common UI contract missing {required}"
        );
    }
    let theme = read_repo("juce_shell/src/HyphaTheme.h");
    for required in [
        "ui_contract::background",
        "ui_contract::normal",
        "ui_contract::muted",
        "ui_contract::flora",
        "usingKimeraTypography",
        "tabularTextWidth",
    ] {
        assert!(
            theme.contains(required),
            "theme bypasses UI contract: {required}"
        );
    }
    let text_button = read_repo("juce_shell/src/HyphaTextButton.cpp");
    assert!(text_button.contains("HyphaTextButton::paintButton"));
    let cmake = read_repo("juce_shell/CMakeLists.txt");
    assert!(cmake.contains("set(KIRIN_PLUGIN_FORMATS AU VST3)"));
    assert!(cmake.contains("FORMATS ${KIRIN_PLUGIN_FORMATS}"));
    assert!(cmake.contains("src/PluginProcessor.cpp"));
    assert!(cmake.contains("src/PluginEditor.cpp"));
    assert!(cmake.contains("src/HyphaTextButton.cpp"));
    assert!(cmake.contains("src/HyphaSpectrumMidSide.cpp"));
    assert!(cmake.contains("src/HyphaSpectrumMidSidePainter.cpp"));
    assert!(cmake.contains("tests/OsAccessUiContractTest.cpp"));
    assert!(cmake.contains("add_test(NAME kirin_ui_render_contract"));
    assert!(cmake.contains("add_kirin_plugin(KirinHyphaPRE"));
    assert!(cmake.contains("add_kirin_plugin(KirinHyphaPOST"));

    let source_gate = read_repo("scripts/test_release_source.sh");
    assert!(source_gate.contains("juce_shell/tests/ui_contract_test.cpp"));
    assert!(source_gate.contains("-Wpedantic -Werror"));
    assert!(source_gate.contains("cargo build -p kirin_hypha_ffi --locked"));
    assert!(source_gate.contains("kirin_hypha_restore_pair_candidate"));
    assert!(source_gate.contains("kirin_hypha_get_paired_pre_locator"));
    assert!(source_gate.contains("kirin_hypha_poll_record_display"));
}

#[test]
fn hover_help_is_one_user_preference_without_touching_measurement_state() {
    let header = read_repo("juce_shell/src/HyphaHoverHelpPreference.h");
    let implementation = read_repo("juce_shell/src/HyphaHoverHelpPreference.cpp");
    let editor = read_repo("juce_shell/src/PluginEditor.cpp");
    let processor = read_repo("juce_shell/src/PluginProcessor.cpp");

    let preferences = read_repo("juce_shell/src/HyphaUiPreferences.cpp");

    assert!(header.contains("class HoverHelpTooltipWindow"));
    assert!(header.contains("i18n::tr (juce::TooltipWindow::getTipFor (component))"));
    assert!(implementation.contains("kHoverHelpKey = \"show_hover_help\""));
    assert!(implementation
        .contains("ui_preferences::write (file, kHoverHelpKey, enabled ? \"1\" : \"0\")"));
    assert!(preferences.contains("KIRIN_HYPHA_UI_PREFERENCES_V1"));
    assert!(implementation.contains("kRefreshIntervalMs = 1000u"));
    assert!(editor.contains("menu.addItem (10, \"Show hover help\""));
    assert!(editor.contains("tooltip.hideTip()"));
    assert!(editor.contains("Hover help changed for this session only"));
    assert!(!processor.contains("show_hover_help"));
    assert!(!processor.contains("HoverHelpPreference"));
}

#[test]
fn screen_language_is_one_user_preference_without_touching_measurement_state() {
    let preferences = read_repo("juce_shell/src/HyphaUiPreferences.cpp");
    let language = read_repo("juce_shell/src/PluginEditorLanguage.cpp");
    let editor = read_repo("juce_shell/src/PluginEditor.cpp");
    let processor = read_repo("juce_shell/src/PluginProcessor.cpp");

    // One shared file: the language is one more key beside hover help, and a write keeps the rest.
    assert!(preferences.contains("constexpr auto kLanguageKey = \"language\""));
    assert!(preferences.contains("juce::SystemStats::getDisplayLanguage()"));
    // Hosted editors follow it; tests and tools keep the language they set.
    assert!(language
        .contains("processorRef.wrapperType != juce::AudioProcessor::wrapperType_Undefined"));
    assert!(language.contains("! hypha::i18n::languageHeld()"));
    assert!(language.contains("Language changed for this session only"));
    assert!(editor.contains("addLanguageMenu (menu);"));
    assert!(editor.contains("if (handleLanguageMenu (result)) return;"));
    // The screen language never reaches the processor, the audio thread or Record.
    assert!(!processor.contains("LanguagePreference"));
    assert!(!processor.contains("i18n::"));
}

#[test]
fn post_pair_surface_selects_an_exact_pre_without_free_text() {
    let editor = read_repo("juce_shell/src/PluginEditor.cpp")
        + &read_repo("juce_shell/src/PluginEditorMeter.cpp")
        + &read_repo("juce_shell/src/PluginEditorMenu.cpp");
    let preview = read_repo("juce_shell/src/PluginEditorPairPreview.cpp");
    let widgets = read_repo("juce_shell/src/HyphaWidgets.cpp");
    let processor = read_repo("juce_shell/src/PluginProcessor.cpp")
        + &read_repo("juce_shell/src/PluginProcessorPairing.cpp")
        + &read_repo("juce_shell/src/PluginProcessorCandidates.cpp");

    assert!(editor.contains("nameField.onSelect = [this] { selectPairPreview(); }"));
    // A click latches the painted single candidate; a fresh complete poll must name that
    let select = preview
        .split_once("void KirinHyphaEditor::selectPairPreview()")
        .unwrap()
        .1
        .split_once("void KirinHyphaEditor::unpairAutomaticNotice()")
        .unwrap()
        .0;
    for required in [
        "painted == pairPreviewShown.generation ? pairPreviewShown : pairPreviewPainted",
        "if (! shown.has_single || nameField.paintedSelectionGeneration() != shown.generation)",
        "showCandidateMenu();",
        "pairPreviewPressed = shown;",
        "refreshPairPreview (true);",
    ] {
        assert!(select.contains(required), "click lost {required}");
    }
    let mismatch = select.find("if (! shown.has_single").unwrap();
    let menu = select.find("showCandidateMenu();").unwrap();
    let latch = select.find("pairPreviewPressed = shown;").unwrap();
    assert!(mismatch < menu && menu < latch && select[menu..latch].contains("return;"));
    let refresh = preview
        .split_once("void KirinHyphaEditor::refreshPairPreview (bool demand)")
        .unwrap()
        .1
        .split_once("void KirinHyphaEditor::selectPairPreview()")
        .unwrap()
        .0;
    for required in [
        "! processorRef.pairPreviewMatches (pairPreview.get())",
        "pairPreviewPressed.has_single && now - pairPreviewPressedAt >= 5.0",
        "pairPreviewPressed.has_single && value.generation != pairPreviewPressed.generation",
        "value.complete && value.has_single",
        "std::strcmp (value.candidate.instance_id, pressed.candidate.instance_id) == 0",
        "handleCandidateMenu (100, chosen);",
    ] {
        assert!(refresh.contains(required), "refresh lost {required}");
    }
    let timeout = refresh
        .find("pairPreviewPressed.has_single && now - pairPreviewPressedAt >= 5.0")
        .unwrap();
    // D01TIME allows a background poll only when there is no manual press.
    // An expired manual press must return to the menu before its own poll.
    let manual = refresh.find("const bool manualPress = pairPreviewPressed.has_single != 0;").unwrap();
    let unread = refresh.find("const bool unread = pairPreview && ! manualPress && kirin_hypha_pair_preview_poll (").unwrap();
    let poll = refresh.find("if (unread || (manualPress && pairPreview && kirin_hypha_pair_preview_poll (").unwrap();
    assert!(manual < unread && unread < timeout && timeout < poll);
    assert_eq!(refresh.matches("kirin_hypha_pair_preview_poll (").count(), 2);
    let expired = refresh[timeout..poll].split_once('{').unwrap().1
        .split_once("\n    }").unwrap().0;
    let rejected = expired.find("processorRef.noteFailedManualPair (juce::String::fromUTF8 (pairPreviewPressed.candidate.instance_id));").unwrap();
    let reset = expired.find("pairPreviewPressed = {};").unwrap();
    let menu = expired.find("showCandidateMenu();").unwrap();
    let leave = expired.find("return;").unwrap();
    assert!(rejected < reset && reset < menu && menu < leave);
    assert!(!expired.contains("handleCandidateMenu ("));
    let fresh = refresh
        .find("pairPreviewPressed.has_single && value.generation != pairPreviewPressed.generation")
        .unwrap();
    let exact = refresh.find("value.complete && value.has_single").unwrap();
    let same_id = refresh
        .find("std::strcmp (value.candidate.instance_id, pressed.candidate.instance_id) == 0")
        .unwrap();
    let connect = refresh.find("handleCandidateMenu (100, chosen);").unwrap();
    let fallback = refresh[connect..].find("showCandidateMenu();").unwrap() + connect;
    assert!(poll < fresh && fresh < exact && exact < same_id && same_id < connect && connect < fallback);
    assert!(refresh[connect..fallback].contains("else"));
    assert_eq!(
        refresh
            .matches("handleCandidateMenu (100, chosen);")
            .count(),
        1
    );
    assert!(editor.contains("hypha::pair_labels::choose"));
    assert!(editor.contains("processorRef.setPairCandidate"));
    assert!(editor.contains("menu.addItem (11, \"Unpair\""));
    assert!(editor.contains("Stop playback to change connection"));
    assert!(editor.contains("In use by another POST:"));
    assert!(editor.contains("processorRef.clearPairCandidate"));
    assert!(!editor.contains("processorRef.setPairName"));
    assert!(widgets.contains("if (onSelect)"));
    assert!(processor.contains("pairDisplayName() const"));
    assert!(processor.contains("clearPairCandidate()"));
    assert!(processor.contains("kirin_hypha_set_pair_target (hyphaHandle, \"\")"));
    assert!(processor.contains("return shortId.isEmpty() ? juce::String() : \"PRE \" + shortId"));
    assert!(processor.contains("return persistPairName;"));
    assert!(!processor.contains("setPairName ("));
}

#[test]
fn hypha_information_and_display_actions_ship_while_capture_validation_stays_debug_only() {
    let editor = read_repo("juce_shell/src/PluginEditor.cpp");
    let information = read_repo("juce_shell/src/PluginEditorInformation.cpp");

    assert!(editor.contains("observatoryView.onInformation = [this] { showInformationMenu(); }"));
    let shipped_information = without_juce_debug_blocks(&information);
    for required in [
        "Loaded v",
        "Update information and downloads (English)",
        "Release notes",
    ] {
        assert!(
            shipped_information.contains(required),
            "shipped HYPHA PRE/POST information menu missing {required}"
        );
    }
    for required in [
        "Show hover help",
        "Show Hybrid VU while recording",
        "Show selected view for this recording",
    ] {
        assert!(
            editor.contains(required),
            "shipped HYPHA PRE/POST operations menu missing {required}"
        );
    }
    assert!(!shipped_information.contains("Capture one exact 4 s PRE/POST range"));
    assert!(information.contains("Capture one exact 4 s PRE/POST range"));
}

#[test]
fn optional_analysis_is_post_only_on_demand_and_isolated_from_existing_schemas() {
    let header = read_repo("crates/kirin_hypha_ffi/include/kirin_hypha_ffi.h");
    for required in [
        "KIRIN_SPECTRUM_BAND_COUNT 256u",
        "KIRIN_SPECTRUM_DISPLAY_RANGE_DB 24.0f",
        "kirin_hypha_set_spectrum_visible",
        "kirin_hypha_set_perceptual_visible",
        "kirin_hypha_set_absolute_visible",
        "kirin_hypha_set_spectrum_channel_mode",
        "kirin_hypha_poll_spectrum",
        "kirin_hypha_poll_perceptual",
        "kirin_hypha_poll_perceptual_batch",
        "kirin_hypha_poll_absolute_batch",
        "KIRIN_PERCEPTUAL_BATCH_CAPACITY 64",
        "KIRIN_ABSOLUTE_BATCH_CAPACITY 64",
    ] {
        assert!(header.contains(required), "Spectrum ABI missing {required}");
    }

    let runtime = read_repo("crates/kirin_measure/src/spectrum_runtime_ingress.rs");
    let ingress = slice_between(
        &runtime,
        "pub fn push_block_from_audio_with_clock",
        "fn advance_stream_generation",
    );
    let enabled_check = ingress
        .find("if !self.enabled.load")
        .expect("hidden Spectrum path must start with an atomic enabled gate");
    let producer_access = ingress
        .find("self.sample_producer.get()")
        .expect("enabled Spectrum path must use its own bounded producer");
    assert!(enabled_check < producer_access);
    for forbidden in ["Mutex", "fs::", "SpectrumAnalyzer", "spawn(", "Vec::"] {
        assert!(
            !ingress.contains(forbidden),
            "Audio ingress contains {forbidden}"
        );
    }

    let exchange = read_repo("crates/kirin_measure/src/spectrum_exchange.rs");
    let protocol = read_repo("crates/kirin_measure/src/analysis_exchange_protocol.rs");
    let lease = read_repo("crates/kirin_measure/src/analysis_lease.rs");
    assert!(protocol.contains("join(\"spectrum\").join(\"request.json\")"));
    assert!(protocol.contains("state_epoch_samples"));
    assert!(exchange.contains("AnalysisLease::for_current_process()"));
    assert!(lease.contains("file.try_lock()"));
    assert!(exchange.contains("join(\"spectrum\").join(\"pre.bin\")"));
    assert!(exchange.contains("join(\"spectrum\").join(\"pre_perceptual.bin\")"));
    assert!(!exchange.contains("plugin_data"));
    assert!(!protocol.contains("plugin_data"));

    let processor = read_repo("juce_shell/src/PluginProcessor.cpp")
        + &read_repo("juce_shell/src/PluginProcessorAnalysis.cpp");
    let demand = read_repo("juce_shell/src/HyphaAnalysisDemand.h");
    let ffi_adapter = read_repo("juce_shell/src/HyphaAnalysisFfiAdapter.h");
    assert!(processor.contains("setAnalysisDemand"));
    assert!(processor.contains("analysisDemandOwner"));
    assert!(processor.contains("hypha::analysis::apply"));
    assert!(processor.contains("ShippingFfiAdapter"));
    assert!(ffi_adapter.contains("&kirin_hypha_set_mid_side_spectrum_visible"));
    assert!(ffi_adapter.contains("&kirin_hypha_set_perceptual_visible"));
    assert!(ffi_adapter.contains("&kirin_hypha_set_absolute_visible"));
    assert!(demand.contains("adapter.setPerceptualVisible (true)"));
    assert!(demand.contains("adapter.setAbsoluteVisible (true)"));
    assert!(demand.contains("class OwnerState"));
    assert!(demand.contains("class ApplicationState"));
    assert!(!processor.contains("submittedAnalysisDemand"));

    let processor_lifecycle = read_repo("juce_shell/src/PluginProcessor.cpp");
    let enable = slice_between(
        &processor_lifecycle,
        "void KirinHyphaProcessorBase::enableWritesNow()",
        "startPreparedFormatServices();",
    );
    let writes_ready = enable
        .find("writesEnabled.store (true")
        .expect("analysis application must wait for the published ready boundary");
    let engine_ready = enable
        .find("analysisApplication.engineReady()")
        .expect("fresh engine must publish its analysis generation as ready");
    let apply_requested = enable
        .find("serviceRequestedAnalysisUnderHandleLock()")
        .expect("latest editor demand must be applied after engine readiness");
    assert!(writes_ready < engine_ready && engine_ready < apply_requested);
    let processor_header = read_repo("juce_shell/src/PluginProcessor.h");
    assert!(processor_header.contains("index < 5u ? index : uint8_t { 0 }"));
    // A new editor opens at 200% (600 x 400); a saved size still comes back as it was.
    assert!(processor_header.contains("preferredSpectrumSize { 3 }"));
    assert!(processor_header.contains("preferredEditorSize { (600u << 16u) | 400u }"));

    let editor = read_repo("juce_shell/src/PluginEditor.cpp")
        + &read_repo("juce_shell/src/PluginEditorAnalysis.cpp");
    // setObservatoryDomain は行数の上限のため PluginEditorNavigation.cpp にある（B-10784）。
    let observatory_editor = read_repo("juce_shell/src/PluginEditorObservatory.cpp")
        + &read_repo("juce_shell/src/PluginEditorNavigation.cpp");
    let resize_contract = read_repo("juce_shell/src/HyphaObservatoryResizeContract.h");
    let time_navigation = read_repo("juce_shell/src/HyphaTimePageNavigation.cpp");
    let time_navigation_header = read_repo("juce_shell/src/HyphaTimePageNavigation.h");
    let analysis_navigation = read_repo("juce_shell/src/HyphaAnalysisNavigation.h");
    assert!(editor.contains("#if ! KIRIN_HYPHA_PRE_DISPLAY"));
    assert!(editor.contains("setAnalysisPage (analysisPage == AnalysisPage::meters"));
    assert!(editor.contains("timePageNavigation.onPageChange"));
    for label in ["HISTORY", "RUN", "DRUM", "SHARP", "LIVE"] {
        assert!(time_navigation.contains(label) || time_navigation_header.contains(label));
    }
    assert!(analysis_navigation
        .contains("Page::meters, Page::run, Page::attack, Page::perceptual, Page::absolute"));
    assert!(observatory_editor.contains("? AnalysisPage::spectrum : AnalysisPage::meters"));
    assert!(editor.contains("syncAnalysisDemand"));
    assert!(editor.contains("processorRef.releaseAnalysisDemand"));
    assert!(!editor.contains("processorRef.setPsbVisible"));
    assert!(editor.contains("AnalysisPage::perceptual"));
    assert!(editor.contains("AnalysisPage::absolute"));
    assert!(editor.contains("sharpnessUsesAbsolute"));
    assert!(editor.contains("pairStatus != KIRIN_PAIR_STATUS_PAIRED"));
    assert!(editor.contains("absoluteView.setSharpnessOnly (sharpnessUsesAbsolute)"));
    assert!(editor.contains("processorRef.pollAbsoluteBatch"));
    assert!(editor.contains("observatorySizeIndex + 1u"));
    assert!(editor.contains("ui::spectrumSizePresets[observatorySizeIndex]"));
    assert!(editor.contains("setSize (preset.width, preset.height)"));
    assert!(editor.contains("setResizable (true, false)"));
    // Any 3:2 size up to 300%, then only the magnified steps on whole device pixels (INV-S39).
    let size_rule = read_repo("juce_shell/src/HyphaEditorSizeConstrainer.h");
    assert!(editor.contains("setConstrainer (&sizeConstrainer)"));
    assert!(
        editor.contains("sizeConstrainer.setSizeLimits (300, 200, largest.width, largest.height)")
    );
    assert!(size_rule.contains("setFixedAspectRatio (1.5)"));
    assert!(size_rule.contains("observatory::nearestMagnifiedSize"));
    assert!(resize_contract.contains("constexpr EditorSize magnifiedStep"));
    assert!(editor.contains("displayViewport (getWidth(), getHeight())"));
    assert!(editor.contains("scaleRoot.setOpaque (true)"));
    assert!(editor.contains("scaleRoot.setBufferedToImage (false)"));
    assert!(resize_contract.contains("return { width, height, 1.0f };"));
    assert!(observatory_editor.contains("observatoryEditorSizePreference"));
    assert!(observatory_editor.contains("applyObservedEditorSize (sizeStamp, restoredEditorSize)"));

    let ui_contract = read_repo("juce_shell/src/HyphaSpectrumUiContract.h");
    for fixed_size in [
        "{ 300, 200, \"100%\"",
        "{ 375, 250, \"125%\"",
        "{ 450, 300, \"150%\"",
        "{ 600, 400, \"200%\"",
        "{ 900, 600, \"300%\"",
    ] {
        assert!(
            ui_contract.contains(fixed_size),
            "POST Spectrum fixed size missing {fixed_size}"
        );
    }

    let processor = read_repo("juce_shell/src/PluginProcessor.cpp")
        + &read_repo("juce_shell/src/PluginProcessorDisplayState.cpp");
    assert!(processor.contains("setObservatoryEditorSizePreference"));
    assert!(processor.contains("editorSizeFromState"));
    assert!(processor.contains("packEditorSize"));
    let editor = read_repo("juce_shell/src/PluginEditor.cpp")
        + &read_repo("juce_shell/src/PluginEditorObservatory.cpp");
    assert!(editor.contains("void KirinHyphaEditor::visibilityChanged()"));
    assert!(editor.contains("commitEditorSizeStateIfSettled (true)"));

    let cmake = read_repo("juce_shell/CMakeLists.txt");
    let post_only_branch = slice_between(
        &cmake,
        "else()\n        target_sources(${TARGET} PRIVATE",
        "endif()",
    );
    assert!(post_only_branch.contains("src/HyphaPerceptualPainter.cpp"));
    assert!(post_only_branch.contains("src/HyphaAbsolutePainter.cpp"));
    assert!(post_only_branch.contains("src/HyphaSpectrumComponent.cpp"));
    assert!(post_only_branch.contains("src/HyphaSpectrumPainter.cpp"));
    assert!(post_only_branch.contains("src/HyphaSpectrumChromePainter.cpp"));
    assert!(post_only_branch.contains("src/HyphaSpectrumFocusTrail.cpp"));
    assert!(post_only_branch.contains("src/HyphaSpectrumFocusTrailPainter.cpp"));
    assert!(post_only_branch.contains("KIRIN_HYPHA_PRE_DISPLAY=0"));

    let focus_trail = read_repo("juce_shell/src/HyphaSpectrumFocusTrail.h");
    assert!(focus_trail.contains("focusTrailCapacity"));
    assert!(focus_trail.contains("sizeof (FocusTrailHistory) < 256u * 1024u"));
    let component = read_repo("juce_shell/src/HyphaSpectrumComponent.cpp");
    assert!(component.contains("snapshot.presentation_end_samples"));
    assert!(component.contains("focusTrail.reset()"));

    let perceptual_history = read_repo("juce_shell/src/HyphaPerceptualHistory.h");
    assert!(perceptual_history.contains("historyCapacity = 60u"));
    assert!(perceptual_history.contains("continuesPrevious"));
    let perceptual = read_repo("crates/kirin_measure/src/perceptual.rs");
    assert!(perceptual.contains("presentation_end_samples"));
    assert!(perceptual.contains("aperture_samples"));
    assert!(perceptual.contains("post.sharpness - pre.sharpness"));

    let plugin_data = read_repo("crates/kirin_measure/src/plugin_data.rs")
        + &read_repo("crates/kirin_measure/src/plugin_data_file.rs");
    assert!(!plugin_data.contains("spectrum"));
}
