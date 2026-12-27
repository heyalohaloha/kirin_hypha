use super::*;

#[test]
fn full_processor_probe_keeps_display_queries_off_the_audio_thread() {
    let probe = source_fixture!(include_str!(
        "../../juce_shell/tests/live_compare_processor_benchmark.cpp"
    ));
    let group = source_fixture!(include_str!(
        "../../juce_shell/tests/live_compare_aax_group_product_test.cpp"
    ));
    for (source, signature) in [(probe, "void process()"), (group, "void processAudio()")] {
        let audio = without_line_comments(function_body(source, signature));
        assert!(!audio.contains("->liveCompareStatus()"));
        assert!(!audio.contains("->liveBlindStatus()"));
    }
    let audio = function_body(probe, "void process()");
    assert!(audio.contains("const bool preOutput = mode > 0;"));
    assert!(audio.contains("hypha::test::exactScaledPcm (actual, input, matchedGain)"));
    assert!(probe.contains("require (hypha::test::exactPcmControls()"));
    let timing = source_fixture!(include_str!(
        "../../juce_shell/tests/live_compare_timing_product_test.cpp"
    ));
    for signature in [
        "void processAudio()",
        "AuditedBlindCommand auditedBlindCommand()",
    ] {
        let audio = without_line_comments(function_body(timing, signature));
        assert!(!audio.contains("->liveCompareStatus()"));
        assert!(!audio.contains("->liveBlindStatus()"));
    }
}
