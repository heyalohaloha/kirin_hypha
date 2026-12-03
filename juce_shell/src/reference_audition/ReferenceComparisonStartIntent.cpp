#include "ReferenceComparisonController.h"

namespace hypha::reference_audition
{
void ReferenceComparisonController::setEditorPresented (bool active, const void* editor) noexcept
{
    const juce::ScopedLock transaction (targetChoiceLock);
    const auto current = referenceEditorGeneration.load (std::memory_order_relaxed);
    if (!active && presentingEditor != editor) return;
    const bool replaced = active && (current & 1u) && presentingEditor != editor;
    if (static_cast<bool> (current & 1u) != active || replaced)
    {
        invalidateBlindWait();
        referenceEditorGeneration.store (current + (replaced ? 2 : 1), std::memory_order_release);
        presentingEditor = active ? editor : nullptr;
    }
    setPresented (active);
}

ReferenceStartIntent::View ReferenceComparisonController::startView() const
{
    const juce::ScopedLock lock (selectionLock);
    return startOwner.view();
}

ReferenceStartIntent::Identity ReferenceComparisonController::startIdentity (int slot) const
{
    const auto source = slotController (slot).requestedGeneration();
    const juce::ScopedLock lock (selectionLock);
    const auto editor = referenceEditorGeneration.load (std::memory_order_acquire);
    // C/B may legitimately use the initial default selection (generation zero).
    return { (editor & 1u) ? editor : 0, slot == 1 ? source : source + 1, restoreEpoch, blindSafetyEpoch.load (std::memory_order_acquire),
             offlineRenderEpoch.load (std::memory_order_acquire) };
}

bool ReferenceComparisonController::recordAuditionIntent (PendingIntent& next)
{
    const auto identity = startIdentity (next.view.slot);
    next.intentId = startOwner.reserveAudition (next.view.slot, identity, true);
    return next.intentId != 0;
}

void ReferenceComparisonController::invalidateBlindWait()
{
    const juce::ScopedLock lock (selectionLock);
    const auto view = startOwner.view();
    if (view.kind == ReferenceStartIntent::Kind::versionBlind && startOwner.isWaiting())
    {
        crossRoleRequest.store (0, std::memory_order_release);
        inheritedVersionRequest.store (0, std::memory_order_release);
        startOwner.end (view.id);
    }
}

ReferenceStartIntent::Id ReferenceComparisonController::requestBlind (ReferenceStartIntent::Press pressed, bool approveLower, bool callbackFresh)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    const auto pressedAt = playingCallbackSerial.load (std::memory_order_acquire);
    // Read the run before the time: a resume between the two reads then shows as another run.
    const auto pressedRun = playingRunGeneration.load (std::memory_order_acquire);
    const auto pressedMs = blindReceiptClock();
    const auto pendingSafety = pendingSafetyEpoch.load (std::memory_order_acquire);
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    if (afterBlindPressTime) afterBlindPressTime();
   #endif
    if (!callbackFresh)
        for (auto* role : { &version, &check, &reference }) role->retireExplicitAReturn();
    const auto state = snapshot();
    const auto who = startIdentity (1);
    if (!who.editor || !(who == pressed.identity) || !state.versionSelection || state.aWindowTarget.slot != 1
        || !state.versionArmable || state.blindLowerAApprovalRequired != approveLower
        || pressed.window != state.aWindowTarget.epoch
        || who.sourceSelection != state.versionSelection->selectionGeneration
        || pendingInputSafety.load (std::memory_order_acquire) == 0
        || outputDecision (output_owner::Activity::versionBlind).refused() || trialActive()) return 0;

    const auto& v = *state.versionSelection;
    const ReferenceBlindApproval offer { v.blindCalibrationGeneration, v.blindRequiredAAttenuationDb };
    if (approveLower && (!offer.valid() || !(offer == pressed.shownApproval))) return 0;
    const auto currentQueued = state.pendingAudition.intentId;
    const bool queueChanged = currentQueued != pressed.queued;
    if (queueChanged)
    {
        const juce::ScopedLock lock (selectionLock);
        // Only a newly minted, ordinary resume of the displayed V may supersede the empty token.
        // inheritVersionWait below also validates the owner's restore, safety and offline epochs.
        if (pressed.queued || !currentQueued || pendingAudition.intentId != currentQueued
            || pendingAudition.view.slot != 1 || !pendingAudition.resume || pendingAudition.switching
            || pendingAudition.identity != v.playbackIdentity || pendingAudition.pressSelection != who.sourceSelection
            || pendingAudition.safetyEpoch != pendingSafety) return 0;
    }
    const bool live = !queueChanged && callbackFresh && v.transportPlaying && v.transportPositionValid;
    // A stopped wait cannot steal C/B. A fresh Play press uses the existing output-owner table instead.
    const bool crossRole = normalOutputSlot.load() > 1 || switchSlot.load() > 1
        || check.hasCurrentOutputClaim() || reference.hasCurrentOutputClaim();
    if (crossRole && (!live || currentQueued != 0)) return 0; // Do not borrow a separate pending audition.
    if (!live && resumeWanted() && activePendingIntent.load() == 0 && !armResume()) return 0;
    const juce::ScopedLock lock (selectionLock);
    const auto prior = startOwner.view();
    if (prior.kind == ReferenceStartIntent::Kind::versionBlind)
        return startOwner.arm (who, !approveLower && startOwner.isWaiting());
    // A waiting C/B is never consumed, not even by a live press (see inheritVersionWait).
    if (prior.kind == ReferenceStartIntent::Kind::audition && prior.slot != 1) return 0;
    // Stage the single-owner transition. A rejected C/B/changed V must not lose its reservation.
    auto next = startOwner;
    if (live) next.end (prior.id);
    const auto id = prior.id && !live ? next.inheritVersionWait (prior.id, who, true) : next.arm (who, true);
    if (!id) return 0;
    if (live && !crossRole) clearPendingAudition();
    else if (!live && !cancelPendingVersion (prior.id, v.playbackIdentity, who.sourceSelection)) return 0;
    startOwner = next;
    blindSource = v.playbackIdentity;
    startApproval = approveLower ? offer : ReferenceBlindApproval {};
    blindPressCallbackSerial = pressedAt;
    liveBlindTransfer = live;
    blindCrossRoleUnconfirmed = crossRole;
    const auto audible = normalOutputSlot.load();
    blindCrossRoleSlot = audible > 1 ? audible
        : switchSlot.load() == 2 || check.hasCurrentOutputClaim() ? 2 : 3;
    expiredCrossRoleBlindId = 0;
    expiredCrossRoleSlot = 0;
    blindCrossRolePressedMs = pressedMs;
    blindCrossRolePressedRun = pressedRun;
    crossRoleRequest.store (crossRole ? id : 0, std::memory_order_release);
    blindCrossRoleSafetyEpoch = pendingSafety;
    blindInheritedNormalVersion = live && normalOutputSlot.load (std::memory_order_acquire) == 1;
    inheritedVersionRequest.store (blindInheritedNormalVersion ? id : 0, std::memory_order_release);
    return id;
}

bool ReferenceComparisonController::endBlindRequest (ReferenceStartIntent::Id id)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    const auto view = startView();
    if (!id || view.id != id || view.kind != ReferenceStartIntent::Kind::versionBlind) return false;
    if (view.phase == ReferenceStartIntent::Phase::running)
    {
        const auto active = version.blind.activeSessionIdentity();
        if (active.valid())
        {
            const juce::ScopedLock lock (selectionLock);
            if (!startOwner.refreshTrial (id, active)) return false;
        }
        else if (version.blind.auditioning()) return false; // An unstable receipt never authorizes END on another trial.
        endBlind();
    }
    else if (blindInheritedNormalVersion)
    {
        // This numbered wait still owns the previous normal V until START.
        // END gives up its resume claim and lets the existing A fade finish.
        int slot = 1;
        normalOutputSlot.compare_exchange_strong (slot, 0, std::memory_order_acq_rel);
        slot = 1;
        switchSlot.compare_exchange_strong (slot, 0, std::memory_order_acq_rel);
        version.forgetHeldSelection();
        // No return fade once the audio thread has already withheld this V after a lapse.
        const auto inherited = inheritedVersionRequest.load (std::memory_order_acquire);
        version.selectA (inherited == 0 || inheritedVersionLapse.load (std::memory_order_acquire) != inherited, true);
    }
    const juce::ScopedLock lock (selectionLock);
    crossRoleRequest.store (0, std::memory_order_release);
    inheritedVersionRequest.store (0, std::memory_order_release);
    return startOwner.end (id);
}

bool ReferenceComparisonController::serviceBlindIntent (double loudness, double peak, bool fresh)
{
    using SI = ReferenceStartIntent;
    const auto view = startView();
    // Only a waiting request can still hold the normal V from before its press, so every way
    // out of this service withdraws the id that an ended or started request had published.
    struct WithdrawUnlessWaiting
    {
        ReferenceComparisonController& owner;
        ~WithdrawUnlessWaiting()
        {
            const juce::ScopedLock lock (owner.selectionLock);
            if (owner.startOwner.view().kind != SI::Kind::versionBlind || !owner.startOwner.isWaiting())
                owner.inheritedVersionRequest.store (0, std::memory_order_release);
        }
    } withdraw {*this};
    if (view.kind != SI::Kind::versionBlind) return false;
    if (view.phase == SI::Phase::running)
    {
        const auto expectedSafety = version.blindOwnerSafety.load (std::memory_order_acquire);
        if (expectedSafety && expectedSafety != blindSafetyEpoch.load (std::memory_order_acquire))
        {
            // Invalidate before choosing whether it was unheard. An overlapping
            // callback must finish proving its sample before that decision.
            if (version.invalidateOwnerBlind())
            {
                finishVersionBlindSession();
                const juce::ScopedLock lock (selectionLock);
                startOwner.end (view.id);
            }
            return true;
        }
        const auto active = version.blind.activeSessionIdentity();
        const juce::ScopedLock lock (selectionLock);
        if (active.valid()) startOwner.refreshTrial (view.id, active);
        else if (!trialActive()) startOwner.retireTrial (view.id, view.trial);
        return true;
    }
    const auto state = snapshot();
    const auto who = startIdentity (1);
    const auto& v = *state.versionSelection;
    if (state.comparisonSlot != 1 || !state.libraryReceived || v.auditionPages == AuditionPageState::readFailed
        || v.state == RuntimeState::rejected || v.state == RuntimeState::disconnected
        || v.selectionGeneration != who.sourceSelection || v.playbackIdentity != blindSource
        || (state.blindLowerAApprovalRequired && !startApproval.valid())
        || (startApproval.valid() && ((v.blindCalibrationGeneration && v.blindCalibrationGeneration != startApproval.calibration)
            || (v.blindLowerAApprovalRequired && v.blindRequiredAAttenuationDb != startApproval.attenuationDb)))
        || pendingInputSafety.load (std::memory_order_acquire) == 0)
    { invalidateBlindWait(); return true; }

    // Heartbeat can stay true briefly in a host that stops sending callbacks. A press
    // cannot start a trial from a block that was already observed before it.
    const bool playedAfterPress = playingCallbackSerial.load (std::memory_order_acquire) != blindPressCallbackSerial;
    if (blindCrossRoleUnconfirmed)
    {
        // C/B keeps its output and reservation unless a new playing block is
        // observed before the existing 400 ms heartbeat window can lap.
        const bool hasReceipt = crossRoleArrivalId.load (std::memory_order_acquire) == view.id;
        const auto at = hasReceipt ? crossRoleArrivalMs.load (std::memory_order_relaxed)
                                   : blindReceiptClock();
        if (pendingSafetyEpoch.load (std::memory_order_acquire) != blindCrossRoleSafetyEpoch || !v.transportPlaying)
        { invalidateBlindWait(); return true; }
        const bool heartbeatBroke = hasReceipt
            ? crossRoleArrivalGapMs.load (std::memory_order_relaxed) >= blindHeartbeatWindowMs
                || crossRoleArrivalRun.load (std::memory_order_relaxed) != blindCrossRolePressedRun
            : !fresh || playingRunGeneration.load (std::memory_order_acquire) != blindCrossRolePressedRun;
        if (heartbeatBroke || at - blindCrossRolePressedMs >= blindHeartbeatWindowMs)
        {
            const juce::ScopedLock lock (selectionLock);
            expiredCrossRoleBlindId = view.id;
            expiredCrossRoleSlot = blindCrossRoleSlot;
            crossRoleRequest.store (0, std::memory_order_release);
            startOwner.end (view.id);
            return true;
        }
        if (!hasReceipt) return true;
        if (!fresh) { invalidateBlindWait(); return true; }
        crossRoleRequest.store (0, std::memory_order_release);
        blindCrossRoleUnconfirmed = false;
    }
    const auto inherited = inheritedVersionRequest.load (std::memory_order_acquire);
    if (blindInheritedNormalVersion
        && (!fresh || (inherited != 0 && inheritedVersionLapse.load (std::memory_order_acquire) == inherited)))
    {
        // The callbacks lapsed before START, so this is now a stopped wait: release the
        // inherited normal V with no return fade. Whichever comes first, this service or the
        // resumed audio block (which then withholds V by itself), the first resumed block is A;
        // the numbered request stays.
        int slot = 1;
        normalOutputSlot.compare_exchange_strong (slot, 0, std::memory_order_acq_rel);
        slot = 1;
        switchSlot.compare_exchange_strong (slot, 0, std::memory_order_acq_rel);
        version.selectA (false);
        version.forgetHeldSelection();
        blindInheritedNormalVersion = liveBlindTransfer = false;
        inheritedVersionRequest.store (0, std::memory_order_release);
        if (fresh) return true; // Audio resumed first: start from the released A on the next service.
    }
    SI::Readiness ready { who, who.editor != 0, fresh, v.transportPlaying && playedAfterPress, v.transportPositionValid,
        v.auditionPages != AuditionPageState::outsideSource, v.auditionBuffered,
        state.blindEligible || (startApproval.valid() && state.blindLowerAApprovalRequired) };
    SI::Id id;
    { const juce::ScopedLock lock (selectionLock); id = startOwner.prepare (ready); }
    if (!id) return true;
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    if (atBlindCommit) atBlindCommit (true);
   #endif
    version.blindOwnerCommitPending.store (true, std::memory_order_release);
    const auto started = tryStartBlind (loudness, peak, state.aWindowTarget.epoch, who.offline, startApproval, liveBlindTransfer);
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    if (atBlindCommit) atBlindCommit (false);
   #endif
    const auto result = started.result == BlindStartResult::started ? SI::Result::started
        : started.result == BlindStartResult::waitForPages ? SI::Result::retryPages
        : started.result == BlindStartResult::waitStopped ? SI::Result::waitStopped
        : started.result == BlindStartResult::waitPosition ? SI::Result::waitPosition
        : started.result == BlindStartResult::waitOutside ? SI::Result::waitOutside : SI::Result::refused;
    const auto after = startIdentity (1);
    bool accepted;
    { const juce::ScopedLock lock (selectionLock); accepted = startOwner.complete (id, result, started.session, after); }
    if (accepted)
    {
        inheritedVersionRequest.store (0, std::memory_order_release);
        version.blindOwnerSafety.store (who.safety, std::memory_order_release);
        if (liveBlindTransfer) clearPendingAudition();
        check.selectA(); reference.selectA(); // yield with the usual fade, only after a real V receipt
    }
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    if (accepted && beforeBlindOutput) beforeBlindOutput();
   #endif
    if (result == SI::Result::started && !accepted) endBlind();
    version.blindOwnerCommitPending.store (false, std::memory_order_release);
    if (accepted)
    {
        version.bSelected.store (false, std::memory_order_release);
        dropResume();
    }
    return true;
}
}
