#pragma once
#include "../src/reference_audition/ReferenceObservationTestHook.h"
#include "ReferenceReadBlockedTest.h"

// The DAW is stopped and C is pressed while the song is being looked at again. The role publishes "waiting" for that look
// between the two looks the press takes: for a moment the song has no identity. The press is for the song still chosen, so
// it waits and is heard when the DAW starts. Another song chosen in that moment does not take the press over.
inline void testReferencePressOverRecheck (const juce::File& sandbox)
{
    namespace control = hypha::tests::reference_control;
    namespace revision = ref::revision_detail;
    const auto root = sandbox.getChildFile ("press-over-recheck");
    require (root.createDirectory().wasOk(), "isolated press-over-recheck fixture");
    (void) publishTwoCheckLibrary (root, 2, true);
    ref::ReferenceComparisonController c (root);
    control::stopWorkers (c); c.configure ({"press-over-recheck-post", {}, 42, true}, 48000, 2);
    require (((juce::Thread&) control::sourceVisual (c, {})).stopThread (-1), "deterministic visual owner");
    static ref::RuntimeV2Controller* runtime; runtime = &control::roleFor (c, {2});
    juce::AudioBuffer<float> block (2, 512);
    int cursor = 0;
    const auto feed = [&] (bool playing) {
        for (int ch = 0; ch < 2; ++ch) for (int n = 0; n < 512; ++n) block.setSample (ch, n, 0.125f);
        c.observeTransport (cursor, true, playing); c.observeAInput (block, cursor, true, playing, true);
        const bool rendered = c.renderSelectedB (block, cursor, true, true, true);
        cursor += 512;
        control::service (c); c.servicePendingAudition (-22, -6, true);
        require (revision::service().waitForIdle (std::chrono::seconds (30)), "the source check finishes");
        return rendered;
    };
    const auto heardWithin = [&] (int polls) { for (int poll = 0; poll < polls; ++poll) if (feed (true)) return true; return false; };
    c.setPresented (true); for (int poll = 0; poll < 6; ++poll) feed (true);
    static juce::String other; static ref::ReferenceComparisonController* comparison; comparison = &c;
    require (c.snapshot().checkReady && c.snapshot().checkTargets.size() >= 2, "two playable Checks are available");
    static bool unnamed, chooses; static int reached;
    for (const bool chooseOther : { false, true })
    {
        c.selectA(); for (int poll = 0; poll < 6; ++poll) require (! feed (false), "a stopped DAW plays A");
        require (c.snapshot().checkArmable, "positive control: C can be pressed while the DAW is stopped");
        const auto song = runtime->visualBinding().source;
        require (song != nullptr && revision::service().deferMonitorForTest (*song), "no look of the monitor's own is under way");
        const auto authority = revision::service().watch (*song);
        const auto now = c.snapshot();
        for (const auto& target : now.checkTargets) if (target.id != now.checkSelection->checkId) other = target.id;
        unnamed = false; reached = 0; chooses = chooseOther;
        authority->unavailable.store (ref::sourceFailureValue ("reference_source_revalidating"), std::memory_order_release);
        ref::referencePressStepTestHook.store ([] (ref::ReferencePressStep step) {
            if (step != ref::ReferencePressStep::queueLooks || reached++ != 0) return;
            if (chooses) (void) comparison->selectCheck (other);
            else control::refreshOnlyFor (*runtime, {});
            unnamed = runtime->snapshot().playbackIdentity.isEmpty(); }, std::memory_order_release);
        const bool kept = c.requestAudition (2, -22, -6);
        ref::referencePressStepTestHook.store (nullptr, std::memory_order_release);
        const auto after = c.snapshot();
        std::cout << "press over a recheck: chooses=" << chooses << " reached=" << reached << " unnamed=" << unnamed << " kept=" << kept
                  << " stage=" << int (after.pendingAudition.stage) << " switching=" << after.switchingSlot << std::endl;
        authority->unavailable.store (0, std::memory_order_release);
        control::sourceRetryDeadline (*runtime, {}) = juce::Time::currentTimeMillis() - 1;
        if (chooseOther)
        {
            require (reached > 0 && ! kept && ! heardWithin (24), "a press for one song does not start another");
            continue;
        }
        require (reached > 0 && unnamed, "positive control: the look published over the press");
        require (kept && (after.switchingSlot == 2 || (after.pendingAudition.waiting() && after.pendingAudition.slot == 2)),
                 "a press over the look waits for the song it was for");
        require (heardWithin (24), "and is heard when the DAW starts");
    }
}
