#pragma once
#include "ReferenceBlindPressFixture.h"
#include "../src/reference_audition/ReferenceBlindHandoffMix.h"

// Use the real controller seam and real PCM after the previous unheard trial retires.
inline void verifyBlindCommitRaces (ref::ReferenceComparisonController& controller,
                                   const WholeSongFixture& fixture, int position)
{
    using SI = ref::ReferenceStartIntent;
    namespace control = hypha::tests::reference_control;
    auto& role = control::roleFor (controller, {1});
    auto feed = [&] (bool playing, bool allowed) {
        require (position + 256 <= fixture.audio.getNumSamples(), "commit race fixture has contiguous PCM");
        juce::AudioBuffer<float> input (2, 256);
        for (int c = 0; c < 2; ++c) input.copyFrom (c, 0, fixture.audio, c, position, 256);
        controller.observeTransport (position, true, playing);
        controller.observeAInput (input, position, true, playing, allowed);
        const auto rendered = controller.renderSelectedB (input, position, true, allowed, allowed);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i)
            require (input.getSample (c, i) == fixture.audio.getSample (c, position + i), "no provisional BLIND sample is authorized");
        require (!rendered, "the dry callback has no comparison output");
        position += 256;
    };
    controller.observeTransport (position, true, true);
    const auto restart = controller.requestBlind (blindPress (controller.snapshot()));
    require (restart != 0, "F6: another press reserves one start");
    bool stopped = false;
    controller.setAtBlindCommitForTest ([&] (bool before) {
        // Re-stop only after the owner has prepared, before the actual start.
        if (before) { controller.observeTransport (position, true, false); stopped = true; }
    });
    feed (true, true);
    control::await ([&] { controller.servicePendingAudition (-14, -2, true); return stopped; },
                    "F6: commit reaches the stop hook");
    controller.setAtBlindCommitForTest ({});
    const auto wait = controller.startView();
    require (stopped && wait.id == restart && wait.phase == SI::Phase::waiting && wait.reason == SI::Reason::stopped
        && !wait.trial.valid(), "F6: stop detected by START keeps the same request without a trial");
    feed (true, true);
    control::await ([&] {
        controller.servicePendingAudition (-14, -2, true);
        return controller.startView().phase == SI::Phase::running;
    }, "F6: the original request resumes");
    const auto resumed = controller.startView();
    require (resumed.id == restart && resumed.phase == SI::Phase::running && resumed.trial.valid(),
        "F6: the original press starts on the next in-song play");
    controller.servicePendingAudition (-14, -2, true);
    require (controller.startView().trial.sequence == resumed.trial.sequence && controller.endBlindRequest (restart),
        "F6: repeated readiness grants only one trial");
    const auto stale = controller.requestBlind (blindPress (controller.snapshot()));
    require (stale != 0, "F4: another valid press at the current safety generation");
    bool bypassed = false;
    controller.setBeforeBlindOutputForTest ([&] { feed (true, false); bypassed = true; });
    feed (true, true);
    control::await ([&] { controller.servicePendingAudition (-14, -2, true); return bypassed; },
                    "F4: commit reaches the bypass hook");
    controller.setBeforeBlindOutputForTest ({});
    if (!bypassed)
    {
        const auto state = controller.snapshot();
        const auto view = controller.startView();
        std::cerr << "Blind bypass setup: id=" << view.id << " phase=" << int (view.phase)
                  << " reason=" << int (view.reason) << " ready=" << state.versionReady
                  << " eligible=" << state.blindEligible << " buffered="
                  << state.versionSelection->auditionBuffered << '\n';
    }
    require (bypassed, "F4: delivered a real bypass callback after acceptance and before audio publication");
    feed (true, true); // Even a valid block immediately after the bypass cannot hear the old trial.
    const auto facts = control::calibrationFor (role, {});
    require (facts.stimulusOneAudibleFrames == 0 && facts.stimulusTwoAudibleFrames == 0,
        "F4: an invalid first render cannot count as credit for either anonymous source");
    controller.servicePendingAudition (-14, -2, true);
    require (controller.startView().id == 0, "F4: the stale request cannot restart normally");
}

// The same C that keeps its stopped reservation can yield its live slot to BLIND.
inline void verifyLiveCBlindTransfer (ref::ReferenceComparisonController& controller,
                                    const WholeSongFixture& fixture)
{
    using SI = ref::ReferenceStartIntent;
    namespace control = hypha::tests::reference_control;
    // The renderer's mixer sees return samples against dry A, but must fade
    // between outgoing C and the new, already attenuated A, not subtract dry A.
    for (float a : { -0.8f, 0.8f })
    {
        const float c = -a, loweredA = a * 0.50118723f; // exactly -6 dB, within float precision
        for (int n = 0; n <= 240; ++n)
        {
            const float old = (240 - n) / 240.0f;
            const float normalReturn = a + (c - a) * old;
            const auto actual = ref::loweredBlindHandoffSample (a, loweredA, &normalReturn, &old, 1);
            const auto expected = c * old + loweredA * (1.0f - old);
            require (std::abs (actual - expected) < 1.0e-6f
                && actual >= std::min (c, loweredA) - 1.0e-6f && actual <= std::max (c, loweredA) + 1.0e-6f,
                "A lowered Blind handoff stays between the opposite-polarity endpoints for every sample");
        }
    }
    controller.setEditorPresented (true);
    require (controller.selectVisualSlot (1), "F5: keep the Version screen visible");
    constexpr int frames = wholeSongObservationFrames;
    juce::AudioBuffer<float> input (2, frames);
    input.clear();
    controller.observeTransport (0, false, false);
    controller.observeAInput (input, 0, false, false, true);
    const auto& capture = control::captureFor (control::roleFor (controller, {1}), {});
    require (control::waitUntil (std::chrono::steady_clock::now() + std::chrono::seconds (30), [&] {
        return capture.observationQueueDrained() && capture.currentAudio() == nullptr;
    }), "F5: consume the earlier fixture seek before the live run");
    require (controller.requestAudition (2, -14, -2), "F5: choose C before playing the uninterrupted passage");
    int position = 0, nextService = 0;
    const auto render = [&] (int at) {
        for (int c = 0; c < 2; ++c) input.copyFrom (c, 0, fixture.audio, c, at, frames);
        controller.renderSelectedB (input, at, true, true, true);
        if (at >= nextService && controller.outputSlot() != 2)
        {
            controller.servicePendingAudition (-14, -2, true);
            nextService = at + 2400; // Same 50 ms cadence as the processor.
        }
    };
    const auto ready = [&] (const auto& s) {
        return controller.outputSlot() == 2 && s.blindEligible && s.versionReady && !s.blindLowerAApprovalRequired;
    };
    WholeSongInputClock clock;
    require (clock.waitFor (controller, fixture, position, ready, 2, 30, render),
        "F5: uninterrupted real playback has both an audible C and a prepared Version");
    // Deliver the next contiguous callback before the press, rather than jumping
    // back to an old position and causing a new Version alignment.
    require (position + frames <= fixture.audio.getNumSamples(), "F5: one more contiguous input block");
    observeWholeSongFixture (controller, fixture, position);
    render (position - frames);
    const auto s = controller.snapshot();
    if (!ready (s))
        std::cerr << "F5 contiguous press state: slot=" << controller.outputSlot() << " vReady=" << s.versionReady
                  << " vEligible=" << s.blindEligible << " lower=" << s.blindLowerAApprovalRequired
                  << " pages=" << static_cast<int> (s.versionSelection->auditionPages)
                  << " why=" << s.versionSelection->rejectionCode << '\n';
    require (ready (s), "F5: a fresh C output and real Version proof coexist at the press");
    controller.setBlindReceiptClockForTest (1000);
    observeWholeSongFixture (controller, fixture, position);
    render (position - frames);
    controller.setBlindReceiptClockForTest (1300);
    const auto id = controller.requestBlind (blindPress (controller.snapshot()), false, true);
    require (id != 0 && controller.outputSlot() == 2, "F5: a fresh press is accepted without clicking A first");
    // The host stopped sending callbacks; simulate the service inside and beyond its heartbeat window.
    controller.servicePendingAudition (-14, -2, true);
    require (controller.startView().id == id && !controller.startView().trial.valid(),
        "An unexpired heartbeat from before the press does not begin a trial");
    controller.setBlindReceiptClockForTest (1500);
    controller.servicePendingAudition (-14, -2, false);
    const auto expired = controller.snapshot();
    require (controller.startView().id == 0 && controller.outputSlot() == 2
        && expired.expiredCrossRoleBlindId == id && expired.expiredCrossRoleSlot == 2,
        "A missing post-press block reports the numbered expiry and retains C");
    controller.setBlindReceiptClockForTest (1600);
    observeWholeSongFixture (controller, fixture, position);
    render (position - frames);
    controller.servicePendingAudition (-14, -2, true);
    require (controller.startView().id == 0 && controller.outputSlot() == 2
        && controller.snapshot().expiredCrossRoleBlindId == id,
        "Resumed playback retains C and does not generate another expiry");
    controller.setBlindReceiptClockForTest (1900);
    const auto missedService = controller.requestBlind (blindPress (controller.snapshot()), false, true);
    require (missedService > id, "A second provisional press is accepted while the heartbeat is fresh");
    controller.setBlindReceiptClockForTest (2200);
    observeWholeSongFixture (controller, fixture, position);
    render (position - frames);
    controller.servicePendingAudition (-14, -2, true);
    require (controller.startView().id == 0 && controller.outputSlot() == 2
        && controller.snapshot().expiredCrossRoleBlindId == missedService,
        "Without a service tick, a new PCM receipt cannot bridge a broken heartbeat");
    // The host idles with no stop report, and playback resumes inside the press itself: after
    // the press took its time, before its request became visible to the audio callback.
    controller.setBlindReceiptClockForTest (2599);
    int resumedInsidePress = 0;
    controller.setAfterBlindPressTimeForTest ([&] {
        ++resumedInsidePress;
        controller.setBlindReceiptClockForTest (2601);
        observeWholeSongFixture (controller, fixture, position);
        render (position - frames);
    });
    const auto straddled = controller.requestBlind (blindPress (controller.snapshot()), false, true);
    controller.setAfterBlindPressTimeForTest ({});
    require (straddled > missedService && resumedInsidePress == 1 && controller.outputSlot() == 2,
        "A press that straddles the resume is still one provisional request over C");
    controller.setBlindReceiptClockForTest (2611);
    observeWholeSongFixture (controller, fixture, position);
    render (position - frames);
    controller.servicePendingAudition (-14, -2, true);
    require (controller.startView().id == 0 && !controller.startView().trial.valid() && controller.outputSlot() == 2
        && controller.snapshot().expiredCrossRoleBlindId == straddled && controller.snapshot().expiredCrossRoleSlot == 2,
        "A resume the press never saw cannot confirm it: C keeps playing and the expiry is reported once");
    controller.servicePendingAudition (-14, -2, true);
    require (controller.startView().id == 0 && controller.outputSlot() == 2
        && controller.snapshot().expiredCrossRoleBlindId == straddled, "The straddled press does not start later");
    const auto fresh = controller.requestBlind (blindPress (controller.snapshot()), false, true);
    require (fresh > straddled, "A new explicit live press is accepted");
    int readWithoutReceipt = 0;
    controller.setAfterCrossRoleReceiptReadForTest ([&] {
        ++readWithoutReceipt;
        controller.setBlindReceiptClockForTest (3007); // 396ms since the press.
        observeWholeSongFixture (controller, fixture, position);
        render (position - frames);
        controller.setBlindReceiptClockForTest (3011);
    });
    controller.setBlindReceiptClockForTest (3006); // Read absent at 395ms.
    controller.servicePendingAudition (-14, -2, true);
    controller.setAfterCrossRoleReceiptReadForTest ({});
    require (readWithoutReceipt == 1, "expiry race: a real timely receipt crossed the stale read");
    controller.servicePendingAudition (-14, -2, true);
    const auto trial = controller.startView();
    require (trial.id == fresh && trial.phase == SI::Phase::running && trial.trial.valid()
        && !controller.snapshot().expiredCrossRoleBlindId,
        "A receipt published before the deadline cannot be discarded by the earlier absent read");
    controller.servicePendingAudition (-14, -2, true);
    require (controller.startView().trial.sequence == trial.trial.sequence && controller.endBlindRequest (fresh),
        "F5: repeat notifications cannot duplicate START");
    controller.setBlindReceiptClockForTest (0);
    controller.selectA (false);
    // Run the stopped-without-stop-notification counterpart on the same real C.
    require (controller.requestAudition (2, -14, -2), "G4: C can be auditioned again");
    controller.servicePendingAudition (-14, -2, true);
    observeWholeSongFixture (controller, fixture, position);
    render (position - frames);
    require (controller.outputSlot() == 2, "G4: C was last actually output");
    require (!controller.requestBlind (blindPress (controller.snapshot()), false, false),
        "G4: a stale callback cannot displace the C the user has not released");
    auto& cRole = control::roleFor (controller, {2});
    require (controller.selectB (-14, -2) && cRole.returningToA(),
        "J1: prepared V starts the ordinary return from C");
    controller.selectA (true, true); // Explicit A while the C switch is already fading.
    controller.servicePendingAudition (-14, -2, true);
    require (cRole.returningToA(), "H2: a fresh callback window preserves the real fade");
    const auto idlePress = controller.requestBlind (blindPress (controller.snapshot()), false, false);
    controller.servicePendingAudition (-14, -2, false);
    require (idlePress != 0 && controller.startView().id == idlePress && !controller.startView().trial.valid(),
        "H2: one explicit A releases its fade on expiry with no further callback");
    require (!cRole.returningToA(), "H2: no C output claim survives expiry");
    observeWholeSongFixture (controller, fixture, position);
    render (position - frames);
    controller.servicePendingAudition (-14, -2, true);
    const auto restarted = controller.startView();
    require (restarted.id == idlePress && restarted.trial.valid(), "G4: real playback starts the existing press exactly once");
    require (controller.endBlindRequest (idlePress), "G4: the trial still has a numbered END");
    controller.selectA();
}

// A C reservation that is not audible yet is never consumed by a press on the Version page.
template <class Host, class Wait>
void verifyPlayingBlindKeepsQueuedC (ref::ReferenceComparisonController& controller, Host&& host, Wait&& wait)
{
    host (false);
    require (controller.requestAudition (2, -14, -2), "M1: C is reserved while stopped");
    const auto queued = controller.snapshot().pendingAudition.intentId;
    host (true);
    controller.servicePendingAudition (std::numeric_limits<double>::quiet_NaN(), -2, true);
    const auto shown = controller.snapshot();
    require (queued != 0 && shown.pendingAudition.intentId == queued && shown.pendingAudition.slot == 2
        && shown.pendingAudition.waiting() && shown.transportPlaying && shown.versionArmable
        && controller.outputSlot() == 0, "M1: C still waits to start while the DAW plays");
    const auto pressed = controller.requestBlind (blindPress (shown), false, true);
    const auto kept = controller.snapshot();
    require (!pressed && controller.startView().id == queued
        && controller.startView().kind == ref::ReferenceStartIntent::Kind::audition
        && kept.pendingAudition.intentId == queued && kept.pendingAudition.slot == 2,
        "M1: a playing BLIND press is refused and the original C reservation stays");
    wait ([] (const auto& s) { return s.checkReady; });
    controller.servicePendingAudition (-14, -2, true);
    require (controller.snapshot().audibleComparisonSlot == 2 && host (true),
        "M1: the reserved C starts without another press");
    controller.servicePendingAudition (-14, -2, true);
    require (controller.snapshot().audibleComparisonSlot == 2 && controller.startView().id == 0
        && !controller.pendingAuditionNeedsService(), "M1: C starts once and no BLIND request exists");
    controller.selectA(); host (false);
}

inline void renderMatchedVersionBeforePause (ref::ReferenceComparisonController& controller,
                                            const WholeSongFixture& fixture, int cursor)
{
    juce::AudioBuffer<float> matchedVersion (2, 256);
    const int stopAt = juce::jmin (cursor, fixture.audio.getNumSamples() - 256);
    for (int channel = 0; channel < 2; ++channel)
        matchedVersion.copyFrom (channel, 0, fixture.audio, channel, stopAt, 256);
    controller.observeTransport (stopAt, true, true);
    controller.observeAInput (matchedVersion, stopAt, true, true, true);
    require (controller.renderSelectedB (matchedVersion, stopAt, true, true, true),
        "render matched V before pausing to exercise actual auto-resume");
}

template <class Host>
void verifyStoppedVersionResumeHandoff (ref::ReferenceComparisonController& controller,
                                       const WholeSongFixture& fixture, int cursor, Host&& host)
{
    controller.setEditorPresented (true);
    renderMatchedVersionBeforePause (controller, fixture, cursor);
    const auto shownBeforeResume = blindPress (controller.snapshot());
    require (!shownBeforeResume.queued, "screen drew V before the normal resume existed");
    host (false);
    controller.servicePendingAudition (-14, -2, true);
    const auto resume = controller.snapshot();
    require (resume.pendingAudition.slot == 1 && resume.pendingAudition.intentId != 0,
        "after V actually starts, stopping arms normal V auto-resume");
    require (!controller.cancelPendingVersion (resume.pendingAudition.intentId, "other-version"),
        "a different version cannot claim the stopped V auto-resume");
    const auto inheritedResume = controller.requestBlind (shownBeforeResume, false, true);
    controller.servicePendingAudition (-14, -2, true);
    require (inheritedResume != 0 && controller.startView().id == inheritedResume
        && !controller.startView().trial.valid() && controller.outputSlot() == 0,
        "a screen drawn before same-V auto-resume can reserve exactly one stopped wait");
    require (controller.endBlindRequest (inheritedResume), "END cancels the inherited wait");
}
