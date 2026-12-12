#include "PluginProcessor.h"

// POST の出力を取る活動の入口は、どれも outputDecision（OutputOwnership.h の表）で決める。状態は、Reference の外は
// processor が、Reference の中（Blind の枠・VERSION BLIND・下げた A・鳴っている役）は controller が集める。
using namespace hypha::output_owner;

States KirinHyphaProcessorBase::externalOutputStates() const
{
    States states = 0;
    if (! stereoWorkflowsSupported()) states |= bit (State::layout);
    if (isNonRealtime()) states |= bit (State::offline);
    if (bypassParam != nullptr && bypassParam->get()) states |= bit (State::bypass);
    if (role == Role::Post)
    {
        states |= liveStates ({ liveCompare.sessionActive.load (std::memory_order_acquire) && liveCompare.authority.permitted(),
                                liveCompare.authority.restoring() || liveCompare.authority.generation() != liveCompare.restoreServiced,
                                liveCompare.completion.pending(), liveCompare.blindScope != 0,
                                liveCompare.postActual.load (std::memory_order_acquire),
                                liveCompare.postTarget.load (std::memory_order_acquire) });
        using Phase = hypha::local_blind::ProductSessionPhase;
        const auto local = localBlindProductSession.view().phase;
        if (local != Phase::idle && local != Phase::returned && local != Phase::failed) states |= bit (State::localBlind);
    }
    if (candidateMeasurementIsolated()) states |= bit (State::candidateSession);
   #if defined (KIRIN_HYPHA_U07Q)
    if (qualification.reserved()) states |= bit (State::signalMeasure);
   #endif
    if (signalMeasureCallback.ownsPostOutput()) states |= bit (State::signalMeasure);
    if (isRecording() || keepPhase() != KIRIN_KEEP_PHASE_IDLE) states |= bit (State::recordKeep);
    return states;
}

States KirinHyphaProcessorBase::outputStates() const
{
    auto states = externalOutputStates();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController != nullptr) states |= referenceAuditionController->ownOutputStates();
   #endif
    return states;
}

States KirinHyphaProcessorBase::outputStatesRealtime ([[maybe_unused]] bool appCallback) noexcept
{
    States states = 0;
    if (! stereoWorkflowsSupported()) states |= bit (State::layout);
    if (isNonRealtime()) states |= bit (State::offline);
    if (bypassParam != nullptr && bypassParam->get()) states |= bit (State::bypass);
    states |= liveStates ({ liveCompare.sessionActive.load (std::memory_order_acquire) && liveCompare.authority.permitted(),
                            liveCompare.authority.restoring() ||
                           #if defined (KIRIN_HYPHA_U07Q)
                            // The PRE taps have no POST session to retire after restore.
                            (role == Role::Post &&
                                liveCompare.authority.generation() != liveCompare.restoreServiced.load (std::memory_order_acquire)),
                           #else
                            liveCompare.authority.generation() != liveCompare.restoreServiced.load (std::memory_order_acquire),
                           #endif
                            liveCompare.completion.pending(), liveCompare.blindScope.load (std::memory_order_acquire) != 0,
                            liveCompare.postActual.load (std::memory_order_acquire),
                            liveCompare.postTarget.load (std::memory_order_acquire) });
    if (localBlindProductSession.ownsOutputRealtime()) states |= bit (State::localBlind);
    if (candidateMeasurementIsolated()) states |= bit (State::candidateSession);
    if (signalMeasureCallback.ownsPostOutput()) states |= bit (State::signalMeasure);
    // The float callback already pins hyphaHandle for its entire duration.
    if (kirin_hypha_is_recording (hyphaHandle) || kirin_hypha_keep_active_realtime (hyphaHandle))
        states |= bit (State::recordKeep);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController != nullptr) states |= referenceAuditionController->ownOutputStatesRealtime (appCallback);
   #endif
    return states;
}

Decision KirinHyphaProcessorBase::outputDecision (Activity activity) const
{
    return decide (activity, outputStates());
}

hypha::live_compare::StartResult KirinHyphaProcessorBase::liveCompareAdmission (bool reuseSession) const noexcept
{
    if (candidateReturning()) return hypha::live_compare::StartResult::returnPending;
    return hypha::live_compare::startResultFor (outputDecision (reuseSession ? Activity::liveBlind : Activity::liveCompare));
}

#if defined (KIRIN_HYPHA_APP_REF_TRIAL) && defined (KIRIN_HYPHA_TEST_WALL_CLOCK) && ! KIRIN_HYPHA_PRE_DISPLAY
bool KirinHyphaProcessorBase::prepareAppTrialOwnershipFixture()
{
    // The actual host's message thread establishes storage identity and creates
    // the Reference controller. The headless test does not pump that timer.
    enableWritesNow();
    return writesEnabled.load (std::memory_order_acquire) && referenceAuditionController != nullptr;
}

void KirinHyphaProcessorBase::appTrialHoldA()
{ referenceAuditionController->appTrialHoldA(); }
void KirinHyphaProcessorBase::appTrialScheduleReturnInterleave()
{ referenceAuditionController->appTrialScheduleReturnInterleave(); }

bool KirinHyphaProcessorBase::withAppTrialOwnershipLocks (const std::function<void()>& whileHeld)
{
    const juce::ScopedLock handle (handleLock);
    const auto reference = referenceAuditionController;
    if (hyphaHandle == nullptr || reference == nullptr)
        return false;
    localBlindProductSession.withAppTrialControlLock ([&]
    {
        reference->withAppTrialGateLock (whileHeld);
    });
    return true;
}
#endif
