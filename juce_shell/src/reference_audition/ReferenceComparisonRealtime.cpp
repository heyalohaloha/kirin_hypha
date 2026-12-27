#include "ReferenceComparisonController.h"
#include "ReferenceBlindHandoffMix.h"

namespace hypha::reference_audition
{
output_owner::States ReferenceComparisonController::ownOutputStatesRealtime ([[maybe_unused]] bool appCallback) const noexcept
{
    static_assert (std::atomic<int>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);
    using namespace output_owner;
    States states = 0;
    if (blindGuardOwned || aInputPaused || blindSessionOpen.load (std::memory_order_acquire)) states |= bit (State::versionBlind);
    if (localBlindOwned) states |= bit (State::localBlind);
    const auto returning = heldA.returning();
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL) && defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    if (appCallback && appTrialReturnInterleave)
    {
        // Serialize the exact control transition between the two reads.
        appTrialReturnInterleave->requestReturn();
        appTrialReturnInterleave = nullptr;
    }
   #endif
    if (returning) states |= bit (State::referenceReturning);
    else if (heldA.held()) states |= bit (State::referenceLowered);
    if ((gateOwners & ~(blindGuardOwned ? 2 : 0)) != 0) states |= bit (State::audition);
    if (normalOutputSlot.load (std::memory_order_acquire) != 0 || activePendingIntent.load (std::memory_order_acquire) != 0)
        states |= bit (State::auditionHeld);
    return states;
}

void ReferenceComparisonController::meetInputFormatRealtime() noexcept
{
    const auto format = inputFormat.load (std::memory_order_acquire);
    if (format == rtInputFormat) return;
    rtInputFormat = format;
    rtPlaying = rtInputAllowed = rtInputObserved = false;
}

void ReferenceComparisonController::observeTransport (std::int64_t position, bool valid, bool playing) noexcept
{
    meetInputFormatRealtime();
    if (rtPlaying && !playing) pendingSafetyEpoch.fetch_add (1, std::memory_order_release);
    rtPlaying = playing;
    version.observeTransport (position, valid, playing);
    check.observeTransport (position, valid, playing);
    reference.observeTransport (position, valid, playing);
}
void ReferenceComparisonController::observeAInput (const juce::AudioBuffer<float>& buffer,
    std::int64_t position, bool valid, bool playing, bool allowed, int clock, std::optional<bool> inputAllowed, AInputClockSignature signature) noexcept
{
    meetInputFormatRealtime();
    const auto request = crossRoleRequest.load (std::memory_order_acquire);
    const bool validPlayingBlock = valid && playing && allowed && buffer.getNumSamples() > 0;
    const auto arrived = validPlayingBlock ? blindReceiptClock() : 0;
    if (!rtInputObserved || rtInputAllowed != allowed)
    {
        pendingInputSafety.store (allowed ? 1 : 0, std::memory_order_release);
        if (!allowed) { blindSafetyEpoch.fetch_add (1, std::memory_order_release); pendingSafetyEpoch.fetch_add (1, std::memory_order_release); }
    }
    rtInputAllowed = allowed;
    rtInputObserved = true;
    aWriters.fetch_add (1);
    visual.beginBoardRecord (clock);
    aInput.observe (visual, buffer, position, valid, playing, inputAllowed.value_or (allowed), clock, signature, allowed, aFeed.load());
    aWriters.fetch_sub (1);
    version.observeAInput (buffer, position, valid, playing, allowed && versionChosen.load (std::memory_order_acquire), false);
    check.observeAInput (buffer, position, valid, playing, allowed, false);
    reference.observeAInput (buffer, position, valid, playing, allowed, false);
    resumedUnderVersion = false;
    if (validPlayingBlock)
    {
        const auto previous = playingCallbackSerial.load (std::memory_order_relaxed);
        // A resume the press could not see as a request still ends the run the press was made in.
        auto run = playingRunGeneration.load (std::memory_order_relaxed);
        if (previous == 0 || arrived - lastPlayingCallbackMs >= blindHeartbeatWindowMs)
            playingRunGeneration.store (++run, std::memory_order_release);
        if (request && crossRoleArrivalId.load (std::memory_order_relaxed) != request)
        {
            crossRoleArrivalRun.store (run, std::memory_order_relaxed);
            crossRoleArrivalMs.store (arrived, std::memory_order_relaxed);
            crossRoleArrivalGapMs.store (previous ? arrived - lastPlayingCallbackMs : blindHeartbeatWindowMs,
                                         std::memory_order_relaxed);
            crossRoleArrivalId.store (request, std::memory_order_release);
        }
        // The callback before this one was a playing block that had normal V selected, and it is a
        // heartbeat window old: the host idled under that V with no stop report.
        if (lastCallbackPlayedVersion && arrived - lastPlayingCallbackMs >= blindHeartbeatWindowMs)
        {
            // Publish before reading the request: either this read sees the reservation or its
            // publisher sees the newer gap serial. The completed serial still follows the lapse.
            resumedUnderVersion = true;
            lastInheritedGapSerial.store (previous + 1, std::memory_order_seq_cst);
            auto waiting = inheritedVersionState.load (std::memory_order_seq_cst);
           #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
            if (afterInheritedWaitRead) afterInheritedWaitRead();
           #endif
            if (waiting && !(waiting & lapseBit))
            {
               #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
                if (beforeInheritedLapse) beforeInheritedLapse();
               #endif
                const auto lapsed = waiting | lapseBit;
                inheritedVersionState.compare_exchange_strong (waiting, lapsed, std::memory_order_acq_rel);
            }
        }
        lastPlayingCallbackMs = arrived;
        // Single audio writer: acquiring the new serial also observes this block's lapse and run.
        playingCallbackSerial.store (previous + 1, std::memory_order_release);
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        if (afterPlayingArrival) afterPlayingArrival();
       #endif
    }
    // A zero-frame callback in an otherwise playing route does not erase
    // the most recent real V block. An actual stop, invalid clock, or bypass does.
    if (buffer.getNumSamples() > 0 || !valid || !playing || !allowed)
        lastCallbackPlayedVersion = validPlayingBlock && normalOutputSlot.load (std::memory_order_acquire) == 1;
}
// Each role with an output path (the selected one, or one still fading back to A) renders from A.
// Their deviations from A are summed, so a switch between roles crossfades and never sums two full sources.
bool ReferenceComparisonController::renderSelectedB (juce::AudioBuffer<float>& buffer,
    std::int64_t position, bool valid, bool allowed, bool returnAllowed, BeforeAudioWrite before, bool* attenuationApplied) noexcept
{
    // The host feeds transport and A before this call. Observe at the same
    // serialized render boundary even when no Version output path was selected.
    BoardRenderedGain boardGain {};
    int boardSlot = 0;
    const auto noteExit = [this, &boardGain, &boardSlot, position]() noexcept {
        visual.finishBoardRecord (boardGain, boardSlot, position);
        version.observeBankRetirementAtComparisonExit();
    };
    struct AtComparisonExit
    {
        const decltype (noteExit)& note;
        ~AtComparisonExit() noexcept { note(); }
    } retirementObservation {noteExit};
    if (buffer.getNumSamples() <= 0)
    {
        if (attenuationApplied) *attenuationApplied = false;
        return false; // No output, but no change to the last rendered role or its return envelope.
    }
    allowed = allowed && ! version.formatHeld.load (std::memory_order_acquire);
    const auto safety = blindSafetyEpoch.load (std::memory_order_acquire);
    const int target = normalOutputSlot.load (std::memory_order_acquire);
    RuntimeV2Controller* paths[3] {};
    juce::AudioBuffer<float>* scratch[3] {};
    int slots[3] {}, count = 0;
    const auto add = [&] (RuntimeV2Controller& role, juce::AudioBuffer<float>& space, int slot) noexcept
    { if (role.hasOutputPath()) { paths[count] = &role; scratch[count] = &space; slots[count++] = slot; } };
    // The callbacks lapsed under a BLIND wait that still held normal V: from that block V has no
    // output until the control thread has retired its selection and resume claim.
    const auto inherited = inheritedVersionState.load (std::memory_order_acquire);
    // START's provisional-output gate still identifies the transaction after the inherited
    // reservation CAS cleared its ID. A gap during that interval cannot fall back to normal V.
    const bool resumedDuringVersionStart = resumedUnderVersion
        && (inherited != 0 || version.blindOwnerCommitPending.load (std::memory_order_acquire));
    if (!(inherited & lapseBit) && !resumedDuringVersionStart) add (version, bScratch, 1);
    add (check, cScratch, 2); add (reference, rScratch, 3);
    bool rendered = false;
    int renderedRole = 0;
    if (count != 0) before();
    if (count == 1)
    {
        const auto wantsStamp = visual.boardRecordOpen() && (slots[0] == 1 || slots[0] == 2);
        rendered = paths[0]->renderSelectedB (buffer, position, valid, allowed, returnAllowed, target == slots[0], safety,
                                               nullptr, nullptr, wantsStamp ? &boardGain : nullptr);
        renderedRole = rendered ? slots[0] : 0;
        boardSlot = wantsStamp ? renderedRole : 0;
    }
    else if (count > 1)
    {
        const int frames = buffer.getNumSamples(), channels = buffer.getNumChannels();
        if (frames < 1 || frames > referenceBlockFrames || channels < 1 || channels > 2)
        {
            for (int index = 0; index < count; ++index) paths[index]->renderSelectedB (buffer, position, valid, false, false);
            const auto applied = heldA.apply (buffer, returnAllowed, false);
            if (attenuationApplied) *attenuationApplied = applied;
            renderedSlot.store (0, std::memory_order_relaxed);
            return false;
        }
        bool audible[3] {}, loweredBlind = false;
        float* outgoingBlend[3] {};
        for (int index = 0; index < count; ++index)
        {
            for (int c = 0; c < channels; ++c) scratch[index]->copyFrom (c, 0, buffer, c, 0, frames);
            juce::AudioBuffer<float> view (scratch[index]->getArrayOfWritePointers(), channels, frames);
            const bool versionPath = slots[index] == 1;
            // Version is rendered first. Collect the outgoing return weights only
            // if this exact block actually applied the approved BLIND attenuation.
            outgoingBlend[index] = loweredBlind && !versionPath
                ? handoffBlend.getWritePointer (slots[index] == 2 ? 0 : 1) : nullptr;
            audible[index] = paths[index]->renderSelectedB (view, position, valid, allowed, returnAllowed,
                target == slots[index], safety, outgoingBlend[index], versionPath ? &loweredBlind : nullptr);
            rendered = rendered || audible[index];
        }
        int first = -1;
        for (int index = count - 1; index >= 0; --index) if (audible[index]) first = index;
        // The role the user chose when it sounds, else the first that still sounds (fading back to A).
        for (int index = 0; index < count; ++index) if (audible[index] && slots[index] == target) renderedRole = slots[index];
        if (renderedRole == 0 && first >= 0) renderedRole = slots[first];
        // Use the outgoing roles' existing return envelope, but its destination
        // is the lowered BLIND sample, not dry A. This is one convex handoff.
        if (loweredBlind && audible[0])
        {
            for (int frame = 0; frame < frames; ++frame)
            {
                float weights[2] {};
                for (int index = 1; index < count; ++index)
                    if (audible[index] && outgoingBlend[index]) weights[index - 1] = outgoingBlend[index][frame];
                for (int channel = 0; channel < channels; ++channel)
                {
                    float returns[2] {};
                    for (int index = 1; index < count; ++index)
                        if (weights[index - 1] > 0.0f) returns[index - 1] = scratch[index]->getSample (channel, frame);
                    buffer.setSample (channel, frame, loweredBlindHandoffSample (buffer.getSample (channel, frame),
                        scratch[0]->getSample (channel, frame), returns, weights, count - 1));
                }
            }
        }
        // Normal role switches keep their existing deviation mix.
        else if (rendered) for (int channel = 0; channel < channels; ++channel)
            for (int frame = 0; frame < frames; ++frame)
            {
                const auto a = buffer.getSample (channel, frame);
                auto output = scratch[first]->getSample (channel, frame);
                for (int index = first + 1; index < count; ++index)
                    if (audible[index]) output += scratch[index]->getSample (channel, frame) - a;
                buffer.setSample (channel, frame, output);
            }
    }
    // Every journal observes A only after the actual output decision. C->B is not an A return.
    if (! rendered && rtInputAllowed && rtPlaying && valid && buffer.getNumSamples() > 0)
    {
        version.confirmAOutput();
        check.confirmAOutput();
        reference.confirmAOutput();
    }
    // 承認して A を下げているなら、出力全体（A・鳴っている役・Blind）に掛ける。役の gain は「下げる前の A」に合わせて
    // あるので、掛けた後も A と合う。オフライン書き出し・bypass には掛けない（returnAllowed）。RETURN は、このブロックの
    // 始めに出力を持つ役が無いときに上げ始める（役が自分の音量より大きく鳴らない）。
    const auto applied = heldA.apply (buffer, returnAllowed, count == 0, before);
    if (attenuationApplied) *attenuationApplied = applied;
    if (applied) boardGain = {}; // global attenuation can itself ramp; never certify it as part of this gain
    // The fact of this block, read by LISTEN's notice: an atomic store only, no wait.
    renderedSlot.store (renderedRole, std::memory_order_relaxed);
    return rendered;
}
}
