use std::fs;
use std::path::PathBuf;

fn repo_root() -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .parent()
        .and_then(|path| path.parent())
        .expect("crate lives below the repository root")
        .to_path_buf()
}

fn read_repo(path: &str) -> String {
    let full_path = repo_root().join(path);
    fs::read_to_string(&full_path)
        .unwrap_or_else(|error| panic!("read {}: {error}", full_path.display()))
}

fn slice_between<'a>(source: &'a str, start: &str, end: &str) -> &'a str {
    let start_index = source.find(start).expect("start marker");
    let end_index = source[start_index..]
        .find(end)
        .map(|offset| start_index + offset)
        .expect("end marker");
    &source[start_index..end_index]
}

fn function_body(source: &str, signature: &str) -> String {
    let source = source
        .lines()
        .map(|line| line.split_once("//").map_or(line, |(code, _)| code))
        .collect::<Vec<_>>()
        .join("\n");
    let start = source.find(signature).expect("function signature");
    let body = &source[start..];
    let open = body.find('{').expect("function body");
    let mut depth = 0;
    for (offset, byte) in body[open..].bytes().enumerate() {
        match byte {
            b'{' => depth += 1,
            b'}' => {
                depth -= 1;
                if depth == 0 {
                    return body[open..=open + offset].to_string();
                }
            }
            _ => {}
        }
    }
    panic!("unterminated function body")
}

#[test]
fn vst_audio_callback_reaches_the_on_demand_attack_lane() {
    assert!(read_repo("juce_shell/src/PluginProcessor.cpp")
        .contains("#include \"ProcessorAudioCallback.h\""));
    let processor = read_repo("juce_shell/src/ProcessorAudioCallback.h");
    let callback = function_body(&processor, "void KirinHyphaProcessorBase::processBlock");
    assert!(callback.contains("feedMeasurementInput (buffer,"));
    let measurement = read_repo("juce_shell/src/PluginProcessorMeasurementIngress.cpp");
    let input = slice_between(
        &measurement,
        "bool KirinHyphaProcessorBase::feedMeasurementInput",
        "void KirinHyphaProcessorBase::pushPairedAnalysis",
    );
    let clock = input
        .find("kirin_hypha_note_capture_window")
        .expect("VST callback must stage an exact clock");
    let audio = input
        .find("kirin_hypha_push_samples")
        .expect("VST callback must submit the same interleaved audio");
    assert!(clock < audio);

    let ffi = read_repo("crates/kirin_hypha_ffi/src/audio_push_transaction.rs");
    let transaction = function_body(&ffi, "fn push_audio_with_watch(");
    assert!(transaction.contains("self.push_optional_analysis(interleaved"));
    let optional = read_repo("crates/kirin_hypha_ffi/src/optional_analysis_clock.rs");
    let ingress = slice_between(
        &optional,
        "pub(super) fn push_optional_analysis",
        "/// Prepare-thread only",
    );
    assert!(ingress.contains("self.attack_runtime.as_ref()"));
    assert!(ingress.contains("runtime.push_block_from_audio("));
    assert!(ingress.contains("clock.and_then(spectrum_input_clock)"));
    assert!(ingress.contains("clock.and_then(attack_timeline_start)"));

    let runtime = read_repo("crates/kirin_measure/src/attack_runtime.rs");
    let ingress = slice_between(
        &runtime,
        "pub fn push_block_from_audio",
        "pub fn try_history",
    );
    let gate = ingress
        .find("if !self.enabled.load")
        .expect("ATTACK ingress must begin with its atomic OFF gate");
    let producer = ingress
        .find("self.sample_producer.get()")
        .expect("enabled ATTACK uses its dedicated bounded producer");
    assert!(gate < producer);
}

#[test]
fn attack_abi_stays_compatible_and_the_product_view_has_a_navigation_route() {
    let header = read_repo("crates/kirin_hypha_ffi/include/kirin_hypha_ffi.h");
    assert!(header.contains("#include \"kirin_hypha_attack_ffi.h\""));
    let header = read_repo("crates/kirin_hypha_ffi/include/kirin_hypha_attack_ffi.h");
    for required in [
        "KIRIN_ATTACK_BATCH_CAPACITY 64u",
        "KIRIN_ATTACK_EVENT_BATCH_CAPACITY 240u",
        "KirinAttackOdfFrame",
        "KirinAttackBatch",
        "KirinAttackEventBatch",
        "KirinAttackStats",
        "kirin_hypha_set_attack_enabled",
        "kirin_hypha_poll_attack_batch",
        "kirin_hypha_poll_attack_events",
        "kirin_hypha_attack_stats",
    ] {
        assert!(header.contains(required), "ATTACK ABI missing {required}");
    }

    let editor = read_repo("juce_shell/src/PluginEditor.cpp");
    let editor_analysis = read_repo("juce_shell/src/PluginEditorAnalysis.cpp");
    let processor = read_repo("juce_shell/src/PluginProcessor.cpp")
        + &read_repo("juce_shell/src/PluginProcessorState.cpp");
    let demand = read_repo("juce_shell/src/HyphaAnalysisDemand.h");
    let navigation = read_repo("juce_shell/src/HyphaAnalysisNavigation.h");
    let time_navigation = read_repo("juce_shell/src/HyphaTimePageNavigation.cpp");
    let time_navigation_header = read_repo("juce_shell/src/HyphaTimePageNavigation.h");
    assert!(editor.contains("activationEnvironmentVariable"));
    assert!(navigation.contains("drumEntryInRelease = false"));
    assert!(editor.contains("drumEntryInRelease && isPost"));
    assert!(editor.contains("publicPage (AnalysisPage::attack)"));
    assert!(editor_analysis.contains("publicPage (page"));
    assert!(editor_analysis.contains("publicDrumAvailable ("));
    assert!(time_navigation.contains("attackButton.setVisible (direct && drumAvailable)"));
    assert!(editor.contains("timePageNavigation.onPageChange"));
    assert!(time_navigation_header.contains("attackButton { \"DRUM\""));
    assert!(editor_analysis.contains("drumAttackAvailable"));
    assert!((read_repo("juce_shell/src/PluginProcessorAnalysis.cpp")
        + &read_repo("juce_shell/src/PluginProcessorAnalysisTypedPart.h"))
        .contains("drumAttackAvailable"));
    assert!(processor.contains("setMeterContextPreference (restoredMeterContext, false)"));
    assert!(!processor.contains("preferredMeterContext.store"));
    let display_state = read_repo("juce_shell/src/PluginProcessorDisplayState.cpp");
    assert!(display_state.contains("releaseAnalysisDemand"));
    assert!(display_state.contains("if (changed && notifyHost)"));
    assert!(time_navigation.contains("choose (Page::attack)"));
    assert!(demand.contains("Page::attack"));
    assert!(demand.contains("Kind::attack"));
    assert!(editor_analysis.contains("setAnalysisDemand"));
    assert!(read_repo("juce_shell/src/HyphaAnalysisFfiAdapter.h")
        .contains("&kirin_hypha_set_attack_enabled"));
    assert!(navigation.contains("attack"));
    assert!(navigation.contains("ATTACK"));
}

#[test]
fn drum_ui_windows_are_the_measurement_windows() {
    // The loupe draws the head step, the body and the shape lead-in from its own constants.
    let contract = read_repo("juce_shell/src/HyphaAttackUiContract.h");
    for (name, value) in [
        ("headBins", kirin_measure::ATTACK_HEAD_BINS),
        ("bodyBins", kirin_measure::ATTACK_BODY_BINS),
        ("shapeLeadBins", kirin_measure::ATTACK_SHAPE_LEAD_BINS),
    ] {
        let line = format!("constexpr std::int64_t {name} = {value};");
        assert!(
            contract.contains(&line),
            "HyphaAttackUiContract.h must declare `{line}`"
        );
    }
}
