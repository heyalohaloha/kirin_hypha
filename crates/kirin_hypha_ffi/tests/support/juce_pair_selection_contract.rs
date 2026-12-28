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
    let manual = refresh
        .find("const bool manualPress = pairPreviewPressed.has_single != 0;")
        .unwrap();
    let unread = refresh
        .find("const bool unread = pairPreview && ! manualPress && kirin_hypha_pair_preview_poll (")
        .unwrap();
    let poll = refresh
        .find("if (unread || (manualPress && pairPreview && kirin_hypha_pair_preview_poll (")
        .unwrap();
    assert!(manual < unread && unread < timeout && timeout < poll);
    assert_eq!(
        refresh.matches("kirin_hypha_pair_preview_poll (").count(),
        2
    );
    let expired = refresh[timeout..poll]
        .split_once('{')
        .unwrap()
        .1
        .split_once("\n    }")
        .unwrap()
        .0;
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
    assert!(
        poll < fresh && fresh < exact && exact < same_id && same_id < connect && connect < fallback
    );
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
