use super::*;

#[test]
fn reentry_product_audio_oracle_reads_only_atomic_fixture_observations() {
    let fixture = source_fixture!(include_str!(
        "../../juce_shell/tests/live_compare_reentry_product_test.cpp"
    ));
    let audio = function_body(fixture, "void processAudio()");
    assert!(!audio.contains("liveCompareStatus"));
    assert_eq!(
        audio.matches("LiveTimingFixtureAccess::audioView").count(),
        2
    );
    let view = function_body(
        source_fixture!(include_str!(
            "../../juce_shell/tests/LiveTimingFixtureAccess.h"
        )),
        "static AudioView audioView",
    );
    for forbidden in [
        "blindStage",
        "blindPreparationReason",
        "String",
        "renderer.",
    ] {
        assert!(!without_line_comments(view).contains(forbidden));
    }
    let pair = source_fixture!(include_str!(
        "../../juce_shell/src/PluginProcessorPairing.cpp"
    ));
    let candidates = source_fixture!(include_str!(
        "../../juce_shell/src/PluginProcessorCandidates.cpp"
    ));
    assert!(
        function_body(pair, "bool KirinHyphaProcessorBase::setPairCandidate").contains(
            "applyPairCandidate (instanceId, name, false) == KIRIN_PAIR_CANDIDATE_SELECTED"
        )
    );
    let apply = function_body(
        pair,
        "KirinPairCandidateResult KirinHyphaProcessorBase::applyPairCandidate",
    );
    let guarded = apply
        .find("kirin_hypha_select_pair_candidate_guarded (")
        .unwrap();
    assert!(apply.find("const auto beforeCommit").unwrap() < guarded);
    assert!(apply.find("self.invalidateLiveComparePair();").unwrap() < guarded);
    assert!(apply[guarded..].contains("this, beforeCommit"));
    let clear = function_body(
        candidates,
        "void KirinHyphaProcessorBase::clearPairCandidate",
    );
    assert!(clear.find("invalidateLiveComparePair()").unwrap() < clear.find("handleLock").unwrap());
    let ffi = source_fixture!(include_str!(
        "../../crates/kirin_hypha_ffi/src/pair_control_ffi.rs"
    ));
    assert!(ffi.contains("before_commit") && ffi.contains("select_pair_candidate_guarded"));
    let blind = function_body(BLIND, "StartResult KirinHyphaProcessorBase::beginLiveBlind");
    assert!(
        blind.contains("blindTiming.begin (requiredAdmission)")
            && blind.contains("blindTimingAuthority")
            && blind.contains("blindTimingRequest")
    );
    assert!(!blind.contains("historyView().kValid"));
    let opening = blind.find("blindTiming.begin (requiredAdmission)").unwrap();
    let publication = blind.find("blindTimingRequest.fetch_add").unwrap();
    assert!(blind.find("matched.store (false").unwrap() < opening);
    assert!(blind.find("sessionGeneration.fetch_add").unwrap() < opening);
    assert!(opening < publication);
    let preparation = source_fixture!(include_str!(
        "../../juce_shell/src/live_compare/LiveBlindPreparation.h"
    ));
    assert!(preparation.contains("command.requiredAdmission != admissionReceipt"));
    let rt = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::processLiveCompare",
    );
    assert_eq!(rt.matches("blindTiming.command()").count(), 1);
    assert!(rt.contains("! liveCompare.blindTiming.failedAndOpen()"));
    for method in [
        "void KirinHyphaProcessorBase::finishLiveCompare",
        "void KirinHyphaProcessorBase::stopLiveCompare (",
    ] {
        let source = if method.contains("finish") {
            BLIND
        } else {
            PROCESSOR_CPP
        };
        assert!(function_body(source, method).contains("cancelTimingAdmission()"));
    }
}
