#include "PluginProcessor.h"
#include "kirin_hypha_local_blind_capture_ffi.h"
#include "reference_audition/ReferenceBlindSession.h"

#include <cmath>

using namespace hypha::live_compare;

void KirinHyphaProcessorBase::finishLiveCompare()
{
    if (role != Role::Post) return;
    endCandidateCompare();
    // End logical ownership now. The published mapping remains leased for the RT fade/ramp.
    liveCompare.sessionActive.store (false, std::memory_order_release);
    liveCompare.renderer.wholeMatch.suspend();
    liveCompare.listenSession.fetch_add (1, std::memory_order_acq_rel); // END ends this LISTEN
    liveCompare.blindTiming.end();
    liveCompare.cancelTimingAdmission();
    ++liveCompare.blindPreparation;
    liveCompare.blind.end();
    liveCompare.blindStage = BlindStage::finishing;
    liveCompare.matched.store (false, std::memory_order_release);
    liveCompare.matchRetained.store (false, std::memory_order_release);
    liveCompare.matchOff.store (false, std::memory_order_release);
    liveCompare.selection.end();
    liveCompare.completion.request();
    requestServiceTimer();
}

// BLIND's own preparation failed inside A/B. The connection, its PRE2 request and the capture
// exclusion are A/B's, so only this trial ends: LISTEN continues with no new confirmation or drain.
bool KirinHyphaProcessorBase::returnBlindToCandidateListen()
{
    if (! candidateCompareActive() || ! liveCompare.sessionActive.load (std::memory_order_acquire))
        return false;
    ++liveCompare.blindPreparation;
    liveCompare.blindTiming.end();
    liveCompare.cancelTimingAdmission();
    liveCompare.blind.end();
    liveCompare.blind.reset();
    liveCompare.blindPreparationReason = RecoveryReason::none;
    liveCompare.blindStage = BlindStage::idle;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController) referenceAuditionController->releaseLocalBlind (liveCompare.blindScope);
   #endif
    liveCompare.blindScope = 0;
    liveCompare.candidate.blindReturned.store (true, std::memory_order_release);
    requestServiceTimer();
    return true;
}

bool KirinHyphaProcessorBase::liveCompareNeedsService() const noexcept
{
    const juce::ScopedTryLock ownership (handleLock);
    if (! ownership.isLocked()) return true; // re-prepare owns the storage; keep the next tick
    const auto publisher = liveCompare.ring.borrowControl();
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    if (afterLiveCompareServiceReadForTest) afterLiveCompareServiceReadForTest();
   #endif
    const bool receiving = (publisher != nullptr && publisher->ring() != nullptr)
        || liveCompare.candidate.receiver.hasStorage();
    return (role == Role::Pre && writesEnabled.load (std::memory_order_acquire) && receiving)
        || candidateMeasurementIsolated() || liveCompare.sessionActive.load (std::memory_order_acquire)
        || (role == Role::Post && writesEnabled.load (std::memory_order_acquire) && liveCompareSupported())
        || liveCompare.authority.restoring() || liveCompare.authority.generation() != liveCompare.restoreServiced
        || liveCompare.completion.command() != liveCompare.finishServiced || liveCompare.blindScope != 0;
}

StartResult KirinHyphaProcessorBase::beginLiveBlind (std::optional<std::uint64_t> pressedTicket)
{
    blindStorageFailed.store (false, std::memory_order_release);
    const auto permission = pressedTicket.value_or (liveCompare.authority.ticket());
    // Freeze the eligible LISTEN receipt when the request arrives, before servicing or acquiring
    // the trial scope. An RT acknowledgement that comes later cannot approve this inheritance.
    const auto atRequest = readGainSnapshot (liveCompare);
    const bool canInherit = atRequest.identity.authority == permission
        && liveCompare.verdict.load (std::memory_order_acquire) == static_cast<std::uint8_t> (Verdict::accepted)
        && currentGainReceipt (liveCompare, atRequest);
    const juce::ScopedLock pairLock (automaticPair.lock);
    using Phase = hypha::local_blind::ProductSessionPhase;
    serviceLiveCompare();
    if (permission != liveCompare.authority.ticket())
        return StartResult::notReady;  // a restore or pair change since the press, checked under the pair lock
    if (! liveCompareSupported() || ! localBlindProductSupported()) return StartResult::unsupportedLayout;
    const auto admission = liveCompareAdmission (true);
    if (admission != StartResult::started) return admission;
    const auto local = localBlindProductView().phase;
    if (local != Phase::idle && local != Phase::returned && local != Phase::failed)
        return StartResult::comparisonBusy;
    const bool startedHere = ! liveCompare.sessionActive.load (std::memory_order_acquire);
    if (startedHere)
    {
        const auto result = startLiveCompare (pressedTicket, false, false);
        if (result != StartResult::started) return result;
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController
        && ! referenceAuditionController->reserveLocalBlind (hypha::output_owner::Activity::liveBlind))
    {
        if (startedHere) stopLiveCompare();
        return StartResult::comparisonBusy;
    }
   #endif
    const auto candidateScopeBeforeBlind = liveCompare.candidate.scope;
    std::uint64_t epoch = 0;
    bool admitted;
    {
        const juce::ScopedLock lock (handleLock);
        admitted = hyphaHandle && kirin_hypha_begin_local_blind (hyphaHandle, &epoch);
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController)
    {
        if (admitted) referenceAuditionController->bindLocalBlind (epoch);
        else referenceAuditionController->releaseLocalBlind (0);
    }
   #endif
    if (! admitted)
    {
        if (startedHere) stopLiveCompare();
        if (epoch == 1) { blindStorageFailed.store (true, std::memory_order_release); return StartResult::notReady; }
        return StartResult::comparisonBusy;
    }
    const bool borrowedCandidateScope = candidateScopeBeforeBlind != 0 && epoch == candidateScopeBeforeBlind;
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    if (afterLiveBlindScopeAcquiredForTest) afterLiveBlindScopeAcquiredForTest();
   #endif
    if (liveCompare.authority.ticket() != permission || ! liveCompare.authority.permitted())
    {
        if (! borrowedCandidateScope) releaseLocalBlindProductScope (epoch);
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        else if (referenceAuditionController) referenceAuditionController->releaseLocalBlind (epoch);
       #endif
        if (startedHere) stopLiveCompare();
        return StartResult::notReady;
    }
    liveCompare.blindScope = epoch;
    liveCompare.candidate.blindReturned.store (false, std::memory_order_release);
    liveCompare.blind.reset();
    liveCompare.blindPreparationReason = RecoveryReason::none;
    ++liveCompare.blindPreparation;
    liveCompare.blindMeasuredEnd = 0;
    liveCompare.blindMatchSince = callbackWallNanos();
    liveCompare.blindPlayedFrom = liveCompare.playedFrames.load (std::memory_order_acquire);
    liveCompare.blindContentNoticeMs = 0.0;
    liveCompare.blindWaiting = MatchFailure::notProven;
    liveCompare.blindInheritedGainRevision = !startedHere && canInherit ? atRequest.revision : 0;
    liveCompare.blindStage = BlindStage::preparing;
    // Every explicit trial owns a new timing admission. A current named MATCH tuple is kept,
    // then re-certified by the first fresh RT proof; old renderer/UI proof never seeds this epoch.
    liveCompare.matched.store (false, std::memory_order_release);
    liveCompare.sessionGeneration.fetch_add (1, std::memory_order_acq_rel);
    const auto requiredAdmission = liveCompare.blindTimingRequest.load (std::memory_order_relaxed) + 1;
    liveCompare.renderer.wholeMatch.suspend(); // P41: BLIND borrows the approved gain, never the LISTEN accumulator.
    liveCompare.blindTiming.begin (requiredAdmission);
    liveCompare.blindTimingAuthority.store (permission, std::memory_order_relaxed);
    liveCompare.blindTimingRequest.fetch_add (1, std::memory_order_release);
    // The only sound during preparation is POST. The match itself can be reused unchanged.
    liveCompare.selection.select (false);
    requestServiceTimer();
    return StartResult::started;
}

void KirinHyphaProcessorBase::serviceLiveBlind()
{
    serviceLiveCompare();
    // A trial that ended by itself (its pair, PRE owner, format, authority or gain lost) never comes back:
    // its answers and RESULT go now, also without a window. A closed window alone ends nothing.
    if (role == Role::Post && liveCompare.blindStage == BlindStage::invalidated) forgetBlindTrial();
    const auto preparingLoss = liveCompare.blindTiming.failure();
    if (preparingLoss != RecoveryReason::none
        && (liveCompare.blindStage == BlindStage::preparing || liveCompare.blindStage == BlindStage::settling
            || liveCompare.blindStage == BlindStage::approval))
    {
        if (returnBlindToCandidateListen()) return;
        liveCompare.blindPreparationReason = preparingLoss;
        liveCompare.blindStage = BlindStage::invalidated;
        stopLiveCompare (preparingLoss);
        return;
    }
    if (liveCompare.blindStage == BlindStage::active)
    {
        if (liveCompare.blind.view().invalidated)
        {
            liveCompare.blindStage = BlindStage::invalidated;
            stopLiveCompare (RecoveryReason::unknown);
        }
        return;
    }
    if (liveCompare.blindStage != BlindStage::preparing && liveCompare.blindStage != BlindStage::settling)
        return;
    const auto status = liveCompareStatus();
    if (! status.active || status.finishing) return;
    // Thirty seconds of playback without a measurable window end the preparation with its reason; POST
    // returns to normal and nothing else waits on it (a stopped DAW is the user's wait, not counted).
    // Every stage before the sources are ready shares it: the timing admission, the MATCH window and an
    // applied MATCH the audio has not taken yet (settling). Playback is the Audio Thread's count of frames
    // the host called playing: a DAW stopped without callbacks adds none, a stalled message thread loses none.
    const auto played = liveCompare.playedFrames.load (std::memory_order_acquire) - liveCompare.blindPlayedFrom;
    if (static_cast<double> (played) >= 30.0 * preparedFormat.sampleRate)
    {
        // An applied MATCH the audio never took is a timing wait, and says so.
        if (liveCompare.blindWaiting == MatchFailure::none) liveCompare.blindWaiting = MatchFailure::notProven;
        if (returnBlindToCandidateListen()) return;
        stopLiveCompare();
        // INV-LC18: a lowered POST (LISTEN's MATCH, or this preparation's) rises to normal as END and RETURN
        // raise it, while the screen keeps the reason. With the session stopped no other gain writer is open.
        if (GainUpdate update (liveCompare.gainRevision); update) liveCompare.postTarget.store (1.0f, std::memory_order_release);
        liveCompare.blindStage = BlindStage::failed;
        return;
    }
    if (liveCompare.blindTimingReceipt.load (std::memory_order_acquire)
        != liveCompare.blindTimingRequest.load (std::memory_order_acquire)) return;
    // A content timing notice (INV-LC10) is told, never waited on: preparation continues.
    if (status.compensationOff || status.verdict != Verdict::accepted)
    {
        liveCompare.blindWaiting = MatchFailure::notProven;
        return;
    }
    // Timing is proven again: what is left is the window filling, said as a signal wait, never a
    // stale timing reason.
    if (liveCompare.blindWaiting == MatchFailure::notProven) liveCompare.blindWaiting = MatchFailure::tooShort;
    const auto gains = readGainSnapshot (liveCompare);
    const bool inherited = gains.coherent && liveCompare.blindInheritedGainRevision != 0
        && gains.revision == liveCompare.blindInheritedGainRevision;
    const bool eligibleGain = inherited || liveCompare.blindStage == BlindStage::settling;
    if (eligibleGain && status.matchReady)
    {
        if (! currentGainReceipt (liveCompare, gains)) return;
        liveCompare.blindGainRevision.store (gains.revision, std::memory_order_release);
        if (! liveCompare.blind.startWith (hypha::reference_audition::secureRandomBit))
        {
            if (returnBlindToCandidateListen()) return;
            liveCompare.blindStage = BlindStage::invalidated;
            stopLiveCompare (RecoveryReason::randomUnavailable);
            return;
        }
        if (! liveCompare.authority.permitted() || ! currentGainReceipt (liveCompare, gains)
            || liveCompare.blindTiming.failure() != RecoveryReason::none)
        { liveCompare.blind.end(); return; }
        liveCompare.blindTiming.end();
        liveCompare.blindStage = BlindStage::active;
        return;
    }
    if (eligibleGain && status.matched && ! status.matchLimited) return; // wait only for the chosen gain ramp
    const auto history = liveCompare.renderer.historyView();
    // A seek back leaves the history behind the last measured end: count fresh audio from its new start,
    // so MATCH measures again half a second after the audio comes, not only past the old end.
    if (history.end < liveCompare.blindMeasuredEnd) liveCompare.blindMeasuredEnd = history.start;
    // Retry on fresh half-second windows only; silence never spins the analyser at UI tick rate.
    const auto stride = static_cast<std::int64_t> (preparedFormat.sampleRate * 0.5);
    if (history.end - liveCompare.blindMeasuredEnd < stride) return;
    liveCompare.blindMeasuredEnd = history.end;
    const auto result = measureLiveCompare();
    liveCompare.blindWaiting = result.failure;
    if (! result.ok()) return;
    const auto held = status.postTarget > 0.0f ? 20.0 * std::log10 (status.postTarget) : 0.0;
    liveCompare.blindPlan = planMatch (result, held);
    liveCompare.blindApprovalRun = liveComparePlaybackRun();
    liveCompare.blindApprovalTimeline = liveCompare.timelineGeneration.load (std::memory_order_acquire);
    if (liveCompare.blindPlan.failure != MatchFailure::none)
    {
        liveCompare.blindWaiting = liveCompare.blindPlan.failure;
        if (returnBlindToCandidateListen()) return;
        stopLiveCompare();
        liveCompare.blindStage = BlindStage::failed;
    }
    else
    {
        // A raise that would peak over the ceiling already here matches on the quieter side at once:
        // PRE stays at unity and POST is lowered, the same choice a trial makes when a later passage
        // reaches the ceiling. END returns POST gradually.
        const auto applied = applyLiveCompareMatch (liveCompare.blindPlan,
            liveCompare.blindPlan.needsApproval ? MatchChoice::lowerPost : MatchChoice::basis);
        liveCompare.blindWaiting = applied.failure;
        if (applied) liveCompare.blindStage = BlindStage::settling;
        else if (applied.failure != MatchFailure::stale && ! returnBlindToCandidateListen())
        {
            stopLiveCompare();
            liveCompare.blindStage = BlindStage::failed;
        }
    }
}

bool KirinHyphaProcessorBase::approveLiveBlindMatch (std::uint64_t generation)
{
    serviceLiveCompare();
    if (liveCompare.blindStage != BlindStage::approval || generation != liveCompare.blindPreparation)
        return false;
    if (liveCompare.blindApprovalRun != liveComparePlaybackRun()
        || liveCompare.blindApprovalTimeline != liveCompare.timelineGeneration.load (std::memory_order_acquire))
    {
        liveCompare.blindStage = BlindStage::preparing;
        ++liveCompare.blindPreparation;
        return false;
    }
    const auto applied = applyLiveCompareMatch (liveCompare.blindPlan, MatchChoice::lowerPost);
    if (! applied)
    {
        liveCompare.blindWaiting = applied.failure;
        if (applied.failure == MatchFailure::stale) liveCompare.blindStage = BlindStage::preparing;
        else if (! returnBlindToCandidateListen())
        {
            stopLiveCompare();
            liveCompare.blindStage = BlindStage::failed;
        }
        ++liveCompare.blindPreparation;
        return false;
    }
    liveCompare.blindStage = BlindStage::settling;
    return true;
}

LiveBlindStatus KirinHyphaProcessorBase::liveBlindStatus() const
{
    LiveBlindStatus status { liveCompare.blindStage, liveCompare.blind.view (liveCompare.blindAnswerPosition()), liveCompare.blindWaiting,
                            liveCompare.blindPlan.lowerPostGainDb, liveCompare.blindPreparation };
    status.candidate = candidateCompareActive();
    status.candidateBypassed = candidateBypassed();
    status.candidateHostInactive = candidateHostInactive();
    if (status.candidate) status.matchSecondsRemaining = liveCompare.renderer.matchSecondsRemaining();
    const auto state = liveCompareStatus();
    const auto receipt = blindReceipt (liveCompare);
    status.reason = state.reason;
    status.signalWait = status.stage == BlindStage::preparing
        && (status.waiting == MatchFailure::tooShort || status.waiting == MatchFailure::notEnoughSignal)
        && guidanceDue (liveCompare.blindMatchSince, callbackWallNanos());
    status.prolongedWait = state.prolongedWait || status.signalWait;
    status.observation = state.observation;
    status.contentHeld = state.contentHeld;
    status.contentUnmeasured = state.contentUnmeasured || (status.trial.answerPosition.moving && !status.trial.revealed);
    status.contentNotRemeasured = state.contentNotRemeasured;
    status.contentUnapplied = state.contentUnapplied || status.trial.needsRelisten;
    status.contentLagFrames = state.contentJumpLagFrames;
    status.contentNoticeMs = liveCompare.blindContentNoticeMs;
    // A notice standing since before this trial still has its amount for RESULT; one that begins after
    // REVEAL is told by the guidance while it stands and never joins RESULT.
    if (status.contentNoticeMs == 0.0 && ! status.trial.revealed && status.contentHeld
        && liveCompare.contentJumpFacts.sampleRate > 0.0)
        status.contentNoticeMs = static_cast<double> (status.contentLagFrames) * 1000.0 / liveCompare.contentJumpFacts.sampleRate;
    status.compensationOff = state.compensationOff;
    status.loopBlock = state.loopBlock;
    status.reaperRestriction = state.reaperRestriction;
    status.timingUnavailable = state.timingUnavailable
        && status.stage != BlindStage::active && status.stage != BlindStage::idle
        && status.stage != BlindStage::finishing;
    status.clockUnavailable = state.clockUnavailable
        && status.stage != BlindStage::active && status.stage != BlindStage::idle
        && status.stage != BlindStage::finishing;
    if ((status.stage == BlindStage::preparing || status.stage == BlindStage::settling || status.stage == BlindStage::approval)
        && liveCompare.blindTiming.failure() != RecoveryReason::none)
    {
        status.stage = BlindStage::invalidated;
        status.reason = liveCompare.blindTiming.failure();
        status.trial = {};
    }
    if (! liveCompare.authority.permitted() && status.stage != BlindStage::idle)
    {
        status.trial = {}; // no stale assignment, played receipts or answer while service is pending
        if (status.reason == RecoveryReason::none) status.reason = RecoveryReason::restored;
        if (status.stage != BlindStage::finishing) status.stage = BlindStage::invalidated;
    }
    else if (status.stage == BlindStage::active && status.trial.invalidated)
    {
        status.stage = BlindStage::invalidated;
        status.reason = status.trial.reason;
    }
    else if (status.stage == BlindStage::active && receipt == BlindReceipt::lost) // never a receipt still on its way
    {
        status.trial = {};
        status.stage = BlindStage::invalidated;
        if (status.reason == RecoveryReason::none) status.reason = state.observation != RecoveryReason::none
            ? state.observation : RecoveryReason::gainChanged;
    }
    return status;
}

bool KirinHyphaProcessorBase::selectLiveBlind (int stimulus)
{
    return liveCompare.authority.permitted() && liveCompare.blindStage == BlindStage::active
        && currentBlindReceipt (liveCompare)
        && liveCompare.blind.select (stimulus, liveCompare.blindAnswerPosition());
}

bool KirinHyphaProcessorBase::revealLiveBlind()
{
    if (! liveCompare.authority.permitted() || liveCompare.blindStage != BlindStage::active
        || ! currentBlindReceipt (liveCompare)) return false;
    const auto notice = liveBlindStatus().contentNoticeMs;
    if (! liveCompare.blind.reveal (liveCompare.blindAnswerPosition())) return false;
    liveCompare.blindContentNoticeMs = notice; // RESULT keeps the estimate it was revealed with
    return true;
}

void KirinHyphaProcessorBase::closeLiveBlind()
{
    ++liveCompare.blindPreparation;
    stopLiveCompare();
    // An explicit END already in progress survives window close. A close alone holds attenuation.
    if (! liveCompare.completion.pending()) liveCompare.blindStage = BlindStage::idle;
    requestServiceTimer();
}
