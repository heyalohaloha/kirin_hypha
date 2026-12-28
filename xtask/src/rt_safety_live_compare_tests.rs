// Live compare: the Audio Thread allocates, locks and blocks nowhere (AGENTS R-12, INV-LC1 to 3).
const RING_H: &str = source_fixture!(include_str!(
    "../../juce_shell/src/live_compare/LiveCompareRing.h"
));
const CORRESPONDENCE_H: &str = source_fixture!(include_str!(
    "../../juce_shell/src/live_compare/LiveCompareCorrespondence.h"
));
const CLOCK_H: &str = source_fixture!(include_str!(
    "../../juce_shell/src/live_compare/LiveCompareClock.h"
));
const SESSION_H: &str = source_fixture!(concat!(
    concat!(
        include_str!("../../juce_shell/src/live_compare/LiveCompareSession.h"),
        include_str!("../../juce_shell/src/live_compare/LiveCompareRendererMembers.h")
    ),
    include_str!("../../juce_shell/src/live_compare/LiveCompareRendererHistory.h")
));
const PROCESSOR_CPP: &str = source_fixture!(concat!(
    include_str!("../../juce_shell/src/PluginProcessorLiveCompare.cpp"),
    include_str!("../../juce_shell/src/PluginProcessorLiveCompareRealtime.cpp")
));
const AUDITION_CPP: &str = source_fixture!(include_str!(
    "../../juce_shell/src/PluginProcessorAudition.cpp"
));
const EDITOR_LIFECYCLE_CPP: &str = source_fixture!(concat!(
    include_str!("../../juce_shell/src/PluginEditorLifecycle.cpp"),
    include_str!("../../juce_shell/src/PluginEditorLifecycleWatchPart.h")
));
const EDITOR_LOCAL_BLIND_CPP: &str = source_fixture!(include_str!(
    "../../juce_shell/src/PluginEditorLocalBlind.cpp"
));
const EDITOR_LIVE_COMPARE_CPP: &str = source_fixture!(concat!(
    include_str!("../../juce_shell/src/PluginEditorLiveCompare.cpp"),
    include_str!("../../juce_shell/src/PluginEditorCompareActions.cpp")
));
const EDITOR_REFERENCE_CPP: &str = source_fixture!(concat!(
    include_str!("../../juce_shell/src/PluginEditorReference.cpp"),
    include_str!("../../juce_shell/src/PluginEditorReferenceRoles.cpp")
));
const REFERENCE_PENDING_CPP: &str = source_fixture!(include_str!(
    "../../juce_shell/src/reference_audition/ReferenceComparisonPending.cpp"
));
const PROCESSOR_PIN_CPP: &str = source_fixture!(include_str!(
    "../../juce_shell/src/PluginProcessorLiveComparePin.cpp"
));
const PIN_CPP: &str = source_fixture!(include_str!(
    "../../juce_shell/src/live_compare/LiveComparePin.cpp"
));
const EDITOR_AUTO_CPP: &str = source_fixture!(include_str!(
    "../../juce_shell/src/PluginEditorLiveCompareAuto.cpp"
));
const MATCH_CPP: &str = source_fixture!(include_str!(
    "../../juce_shell/src/live_compare/LiveCompareMatch.cpp"
));
#[path = "rt_safety_content_timing_tests.rs"]
mod content_timing_tests;
#[path = "rt_safety_live_blind_tests.rs"]
mod live_blind_tests;
#[path = "rt_safety_live_compare_reentry_tests.rs"]
mod live_compare_reentry_tests;
#[path = "rt_safety_live_compare_timing_tests.rs"]
mod live_compare_timing_tests;
#[path = "rt_safety_live_compare_multimono_tests.rs"]
mod multimono_tests;
#[path = "source_contract_body.rs"]
mod source_contract_body;
use source_contract_body::function_body;
#[path = "rt_safety_reference_ownership.rs"]
mod reference_ownership;
fn without_line_comments(source: &str) -> String {
    source
        .lines()
        .map(|line| line.split("//").next().unwrap_or(""))
        .collect::<Vec<_>>()
        .join("\n")
}
#[test]
fn live_compare_audio_thread_code_avoids_blocking_work() {
    for (name, source) in [
        ("LiveCompareRing.h", RING_H),
        ("LiveCompareCorrespondence.h", CORRESPONDENCE_H),
        ("LiveCompareClock.h", CLOCK_H),
        (
            "LiveCompareAlign.h",
            source_fixture!(include_str!(
                "../../juce_shell/src/live_compare/LiveCompareAlign.h"
            )),
        ),
        (
            "LiveCompareLoop.h",
            source_fixture!(include_str!(
                "../../juce_shell/src/live_compare/LiveCompareLoop.h"
            )),
        ),
        (
            "PluginProcessorLiveCompare.cpp processLiveCompare",
            function_body(
                PROCESSOR_CPP,
                "void KirinHyphaProcessorBase::processLiveCompare",
            ),
        ),
    ] {
        let code = without_line_comments(source);
        for forbidden in [
            "mutex",
            ".lock(",
            ".lock (",
            "new ",
            "delete ",
            "malloc",
            "calloc",
            "realloc",
            "free(",
            "std::vector",
            "std::string",
            "std::function",
            "std::thread",
            "std::filesystem",
            "fstream",
            "fopen",
            "printf",
            "sleep",
            "wait(",
            "wait (",
            "juce::",
        ] {
            assert!(
                !code.contains(forbidden),
                "{name} must not contain {forbidden}"
            );
        }
    }
}

#[test]
fn live_compare_shared_state_is_atomic_and_proven_before_output() {
    for required in [
        "static_assert (std::atomic<float>::is_always_lock_free);",
        "std::atomic<float> samples[",
        "h.seq.store (seq + 1, std::memory_order_relaxed);",
        "h.seq.store (seq + 2, std::memory_order_release);",
    ] {
        assert!(
            RING_H.contains(required),
            "LiveCompareRing.h lost {required}"
        );
    }
    for required in [
        "if (! ring.matches (pairKey, sampleRate))",
        "const bool loopVerified = runtimeProof ? runtimeVerified : kValid && block.loop.active",
        "runtimeVerified = readTiming (ring.header.timing, runtimePeer) && runtimePeer.active",
        "loopAddressIsCurrent (runtimePeer.anchor, runtimePeer.block, block, k,",
        "runtimePeer.sequence != ring.header.timing.sequence.load (std::memory_order_acquire)",
        "timeline.observe (loopVerified ? verifiedBlock : block, sampleRate,",
        "alignedReadStart (block.clock, k, late.at (k, align), decision.preStart)",
        "if (decision.timelineChanged)",
        "! block.loop.active",
        "profile.invalidateOnDisagreement",
        "if (start < runStart)",
        "return Verdict::torn;",
    ] {
        assert!(
            CORRESPONDENCE_H.contains(required),
            "LiveCompareCorrespondence.h lost {required}"
        );
    }
    // The AU projection is audited with clock preparation; the PCM path keeps that same rule.
    assert!(function_body(
        source_fixture!(include_str!(
            "../../juce_shell/src/live_compare/LiveCompareReadAnchors.h"
        )),
        "static bool loopJoin ("
    )
    .contains("corroborateLoop ("));
    assert!(CLOCK_H.contains("ClockBasis::pluginFrames"));
}

#[path = "rt_wait_guard_tests.rs"]
mod rt_wait_guard_tests;
#[test]
fn live_compare_output_is_proven_last_and_non_rt_setup_stays_off_the_audio_thread() {
    // INV-LC4: PRE only in proven blocks; a lost proof switches at the block start.
    for required in [
        "report.verdict = decision.verdict;",
        "if (timingBlock != RecoveryReason::none)",
        "report.verdict = Verdict::loopUnproven;",
        "if (report.verdict != Verdict::accepted)",
        "weight = 0.0f; // switch to POST at the block start",
        "fadeSeconds = 0.005",
        "if (ring.header.demand.load (std::memory_order_acquire) == 0",
        "&& ring.header.candidate.readers.load (std::memory_order_acquire) == 0)",
    ] {
        assert!(
            SESSION_H.contains(required),
            "LiveCompareSession.h lost {required}"
        );
    }
    let render = function_body(SESSION_H, "RenderReport renderBlock (");
    let feed = function_body(SESSION_H, "bool feed (");
    for body in [render, feed].map(without_line_comments) {
        assert!(
            !rt_wait_guard_tests::has_wait_operation(&body),
            "RT body must not use a wait operation"
        );
        for forbidden in ["make_unique", "new ", "mutex", "sleep"] {
            assert!(
                !body.contains(forbidden),
                "RT body must not contain {forbidden}"
            );
        }
    }
    // The comparison path keeps A observed before any B output and gives the live compare the
    // last word only when no other audition rendered; the PRE product only feeds.
    let reference = AUDITION_CPP
        .find("referenceAuditionController->observeAInput")
        .unwrap();
    let live_post = AUDITION_CPP
        .find("processLiveCompare (buffer, clock, bypassed, nonRealtimeMode, referenceRendered);")
        .unwrap();
    assert!(reference < live_post);
    assert!(AUDITION_CPP
        .contains("processLiveCompare (buffer, clock, bypassed, nonRealtimeMode, false);"));
    // Mapping, naming, sleeping and waiting stay in the message-thread functions.
    let rt = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::processLiveCompare",
    );
    for forbidden in [
        "collectWithin",
        "publishMapping",
        "SharedRingMapping>()",
        "sleep_for",
    ] {
        assert!(
            !rt.contains(forbidden),
            "processLiveCompare must not contain {forbidden}"
        );
    }
}

// INV-LC12: a session survives its editor, never overlaps another audition, never
// follows a changed pair or a closed PRE ring, and AAX offers it only where no multi-mono channel
// takes part (INV-LC9).
#[test]
fn live_compare_sessions_survive_window_close_but_not_authority_changes() {
    let destructor = function_body(EDITOR_LIFECYCLE_CPP, "KirinHyphaEditor::~KirinHyphaEditor");
    assert!(!destructor.contains("processorRef.stopLiveCompare();"));
    assert!(!destructor.contains("processorRef.closeLiveBlind();"));
    let editor = source_fixture!(include_str!(
        "../../juce_shell/src/PluginEditorObservatory.cpp"
    ));
    let visibility = function_body(editor, "void KirinHyphaEditor::visibilityChanged");
    assert!(!visibility.contains("processorRef.stopLiveCompare();"));
    assert!(!visibility.contains("processorRef.closeLiveBlind();"));
    let blind = function_body(
        EDITOR_LOCAL_BLIND_CPP,
        "void KirinHyphaEditor::openLocalBlindProduct",
    );
    assert!(blind.contains("processorRef.stopLiveCompare();"));
    let refresh = function_body(
        EDITOR_LIVE_COMPARE_CPP,
        "bool KirinHyphaEditor::refreshLiveCompare",
    );
    assert!(refresh.contains("processorRef.serviceLiveCompare();"));
    assert!(refresh.contains("processorRef.takeLiveComparePreWait()"));
    let process = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::processLiveCompare",
    );
    assert!(process.contains("liveCompare.preWaitSeen.store (true"));
    let service = function_body(
        source_fixture!(include_str!(
            "../../juce_shell/src/live_compare/LiveCompareSessionService.h"
        )),
        "bool KirinHyphaProcessorBase::serviceLiveCompare",
    );
    for required in [
        "runtimePairKey (pre.toStdString(), runtimePairProcessId) == mapping->key()",
        "ownerClosed.load (std::memory_order_acquire) == 0",
        "stopLiveCompare();",
        "stopLiveCompare (pairChanged ? hypha::live_compare::RecoveryReason::pairChanged",
        ": hypha::live_compare::RecoveryReason::preUnavailable",
    ] {
        assert!(
            service.contains(required),
            "serviceLiveCompare must check {required}"
        );
    }
    let supported = function_body(
        PROCESSOR_CPP,
        "bool KirinHyphaProcessorBase::liveCompareSupported",
    );
    assert!(supported.contains("! aaxMultiMonoMember()"));
    let start = function_body(
        PROCESSOR_CPP,
        "hypha::live_compare::StartResult KirinHyphaProcessorBase::startLiveCompare",
    );
    assert!(start.contains("if (! liveCompareSupported())"));
    assert!(start.contains("liveCompare.gain.store (1.0f"));
}

// INV-LC14: POST is lowered only by an approved MATCH choice, the attenuation stays until the
// explicit RETURN, offline render, bypass and another audition's output are never touched, a PRE
// block over the guard never sounds, and no other audition starts on top of a held attenuation.
#[test]
fn live_compare_post_attenuation_is_approved_held_and_never_offline() {
    let rt = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::processLiveCompare",
    );
    let ring_section = rt.find("liveCompare.ring.withRealtime").unwrap();
    let held = rt
        .find("if (! rendered && usable && ! outputTaken)")
        .unwrap();
    assert!(ring_section < held);
    // Held POST never rises above a pending BLIND quieter-side match, committed on the read revision.
    assert!(rt.contains("liveCompare.postLevel.apply (buffer.getArrayOfWritePointers(), channels, frames, levelPost (postTarget));"));
    assert!(rt.contains("GainUpdate update (liveCompare.gainRevision, revision);"));
    assert!(rt.contains("|| report.guardTripped"));
    assert!(
        rt.contains("liveCompare.blind.fallback (blindCommand, frames, preparedFormat.sampleRate)")
    );
    let apply = function_body(
        PROCESSOR_CPP,
        "hypha::live_compare::MatchApplication KirinHyphaProcessorBase::applyLiveCompareMatch",
    );
    assert!(apply.contains("validateMatchPlan (plan, choice)"));
    assert!(apply.contains("std::min (1.0f, linear (postDb))"));
    let stop = function_body(
        PROCESSOR_CPP,
        "void KirinHyphaProcessorBase::stopLiveCompare",
    );
    assert!(
        !stop.contains("postTarget"),
        "ending a session must not release the held attenuation"
    );
    let render = function_body(SESSION_H, "RenderReport renderBlock (");
    assert!(render.contains("guardFailure (block.frames, preLevel.peak (preGain), ceilingLinear)"));
    assert!(render.contains("report.guardTripped = true;"));
    // Every entry asks the one output ownership table first (Blind; Reference B, C, V and VERSION
    // BLIND and controller presses/waits); the liveHeld column refuses them until RETURN.
    let blind = function_body(
        EDITOR_LOCAL_BLIND_CPP,
        "void KirinHyphaEditor::openLocalBlindProduct",
    );
    assert!(blind.contains("outputDecision (hypha::output_owner::Activity::localBlind)"));
    assert!(blind.contains("owner.cause == State::liveHeld"));
    reference_ownership::assert_version_and_audition_routes(
        EDITOR_REFERENCE_CPP,
        REFERENCE_PENDING_CPP,
    );
}

// INV-LC15: PIN fixes one project range without padding or joining and goes through Local Blind's
// own admission and acceptance. 1.1.52 shows no entry to it (MENU, footer, editor): the mechanism
// stays until its removal in a later release.
#[test]
fn live_compare_pin_keeps_one_range_through_blind_admission_without_an_entry() {
    assert!(PIN_CPP.contains("project.runStart > start"));
    assert!(PIN_CPP.contains("PinFailure::notOneRange"));
    let pin = function_body(
        PROCESSOR_PIN_CPP,
        "hypha::live_compare::LivePinResult KirinHyphaProcessorBase::pinLiveCompareForBlind",
    );
    let pinned = pin.find("hypha::live_compare::pinLatest").unwrap();
    let admitted = pin.find("localBlindCaptureAvailability()").unwrap();
    let accepted = pin
        .find("localBlindProductSession.acceptCapturedPair")
        .unwrap();
    assert!(pinned < admitted && admitted < accepted);
    assert!(pin.contains("releaseLocalBlindProductScope (scopeEpoch);"));
    assert!(pin.contains("localBlindProductSession.failCaptureRequest();"));
    let menu = source_fixture!(include_str!(
        "../../juce_shell/src/PluginEditorLiveBlind.cpp"
    ));
    let view = source_fixture!(concat!(
        include_str!("../../juce_shell/src/HyphaObservatoryView.h"),
        include_str!("../../juce_shell/src/HyphaObservatoryLayoutAccessors.h")
    ));
    let footer = source_fixture!(include_str!(
        "../../juce_shell/src/HyphaObservatoryLiveCompare.cpp"
    ));
    let header = source_fixture!(concat!(
        include_str!("../../juce_shell/src/PluginEditor.h"),
        include_str!("../../juce_shell/src/PluginEditorSizeNoticeMembers.h")
    ));
    for (source, entry) in [
        (EDITOR_LIVE_COMPARE_CPP, "pinLiveCompareForBlind"),
        (header, "pinLiveCompareForBlind"),
        (menu, "\"PIN 4 S\""),
        (menu, "pinLiveCompareForBlind"),
        (view, "livePinButton"),
        (view, "onLiveComparePin"),
        (footer, "observatory-live-pin"),
    ] {
        assert!(
            !source.contains(entry),
            "1.1.52 shows no PIN 4 S entry: {entry}"
        );
    }
    let handled = function_body(menu, "bool KirinHyphaEditor::handleLiveCompareMenu");
    assert!(handled.contains("result > 44") && handled.contains("setLiveCompareAutoAlign"));
}

// INV-LC16: AUTO moves PRE's gain only, through the approved point (the ceiling and the reach of the
// last explicit MATCH), ramps it on the Audio Thread, and stops wherever the session or Blind starts.
#[test]
fn live_compare_auto_follows_pre_only_within_the_approved_point() {
    let follow = function_body(EDITOR_AUTO_CPP, "void KirinHyphaEditor::followLiveCompare");
    assert!(follow.contains("hypha::live_compare::followStep ("));
    assert!(follow.contains("a.ceilingDbtp"));
    assert!(follow.contains("processorRef.followLiveCompareGain (step.preGainDb)"));
    for forbidden in [
        "applyLiveCompareMatch",
        "returnLiveComparePostToNormal",
        "postTarget.store",
        "ceilingLinear",
    ] {
        assert!(!follow.contains(forbidden), "AUTO must not use {forbidden}");
    }
    let gain = function_body(
        PROCESSOR_CPP,
        "bool KirinHyphaProcessorBase::followLiveCompareGain",
    );
    assert!(gain.contains("liveCompare.gain.store ("));
    assert!(gain.contains("GainUpdate update (liveCompare.gainRevision)"));
    assert!(!gain.contains("postTarget") && !gain.contains("ceilingLinear"));
    let step = function_body(MATCH_CPP, "FollowStep followStep (");
    assert!(
        !step.contains("result.ceilingDbtp"),
        "a window's own ceiling never raises the approved one"
    );
    assert!(step.contains("followReachDb") && step.contains("followToleranceDb"));
    // 1.1.52 shows no PIN entry, so LISTEN and END are the editor's resets.
    assert!(
        EDITOR_LIVE_COMPARE_CPP
            .matches("liveCompareAuto = {};")
            .count()
            >= 2,
        "LISTEN and END reset AUTO"
    );
    let render = function_body(SESSION_H, "RenderReport renderBlock (");
    assert!(render.contains("preLevel.settle (preGain);"));
    assert!(render.contains("const float gain = preLevel.next (preGain);"));
}
#[path = "rt_safety_live_compare_hdc_tests.rs"]
mod hdc_tests;
