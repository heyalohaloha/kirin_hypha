use super::*;

#[test]
fn live_compare_holds_pre_while_host_delay_compensation_is_off() {
    let patch = source_fixture!(include_str!(
        "../../juce_shell/patches/0009-aax-delay-compensation-state.patch"
    ));
    assert!(patch.contains("case AAX_eNotificationEvent_DelayCompensationState:"));
    assert!(patch.contains("size == sizeof (int32_t)"));
    assert!(patch.contains(
        "kirinHostDelayCompensationStateChanged (*static_cast<const int32_t*> (data) != 0);"
    ));
    let apply = source_fixture!(include_str!("../../scripts/apply_juce_patches.sh"));
    let verify = source_fixture!(include_str!("../../scripts/verify_juce_patch_state.sh"));
    assert!(apply.contains("0009-aax-delay-compensation-state.patch"));
    assert!(verify
        .contains("0009-aax-delay-compensation-state.patch::--unidiff-zero --ignore-whitespace"));
    let hook = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::kirinHostDelayCompensationStateChanged",
    );
    // The host publishes one packed proof: flag and revision cannot tear between loads.
    let compact = |source: &str| {
        without_line_comments(source)
            .split_whitespace()
            .collect::<String>()
    };
    let publication = compact(hook);
    assert!(publication.contains("liveCompare.compensationState.store("));
    assert!(publication.contains("|off,std::memory_order_release)"));
    let receiver = source_fixture!(include_str!(
        "../../juce_shell/src/live_compare/CandidateReceiver.h"
    ));
    let control = source_fixture!(include_str!(
        "../../juce_shell/src/live_compare/CandidateProcessorControl.h"
    ));
    let receiver_body = "void KirinHyphaProcessorBase::processCandidateReceiver";
    let candidate = compact(function_body(control, receiver_body));
    assert_eq!(candidate.matches("compensationState.load(").count(), 1);
    assert!(candidate
        .contains("compensation=liveCompare.compensationState.load(std::memory_order_acquire)"));
    assert!(candidate.contains("(compensation&1u)!=0,compensation,offline"));
    assert!(receiver.contains("block.clockValid = block.clockValid && !compensationOff"));
    assert!(receiver.contains("compensationRevision != compensationSeen"));
    let rt = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::processLiveCompare",
    );
    let post = compact(rt);
    assert_eq!(post.matches("compensationState.load(").count(), 1);
    assert!(post.contains("compensationRevision=block.compensationProof=liveCompare.compensationState.load(std::memory_order_acquire)"));
    assert!(post.contains("compensationOff=(compensationRevision&1u)!=0"));
    assert!(post.contains("compensationRevision!=liveCompare.compensationSeen"));
    assert!(rt.contains("block.afterGap = true;"));
    assert!(rt.contains("preSelected && ! compensationOff"));
    assert!(rt.contains("(preSelected && compensationOff && ! report.guardTripped)"));
    let content = source_fixture!(include_str!(
        "../../juce_shell/src/PluginProcessorContentTiming.cpp"
    ));
    let monitor = function_body(
        content,
        "void KirinHyphaProcessorBase::serviceLiveContentTiming",
    );
    assert!(monitor.contains("state.compensationOff"));
    let recovery = source_fixture!(include_str!(
        "../../juce_shell/src/HyphaLiveCompareRecoveryText.h"
    ));
    assert!(recovery.contains("Compensation off: enable it (POST)"));
}
