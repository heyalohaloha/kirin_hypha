#include "PluginProcessor.h"
#include "reference_audition/ReferenceTrackingGain.h"
#if defined (__APPLE__) && defined (KIRIN_HYPHA_APP_REF_TRIAL) \
    && defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET) && ! KIRIN_HYPHA_PRE_DISPLAY
 #include "app_compare/PostHelperMacProductPortFactory.h"
#endif

void KirinHyphaProcessorBase::requestServiceTimer()
{
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread())
        startTimer (50);
    else
        triggerAsyncUpdate();
}

void KirinHyphaProcessorBase::handleAsyncUpdate()
{
    startTimer (50);
    serviceReferencePendingAudition();  // 準備の完了の知らせは次の周期を待たない
}

void KirinHyphaProcessorBase::timerCallback()
{
    // Both direct message-thread scheduling and async scheduling reach this
    // callback. Do not tie the one-shot POST binding to only the async path.
   #if defined (__APPLE__) && defined (KIRIN_HYPHA_APP_REF_TRIAL) \
       && defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET) && ! KIRIN_HYPHA_PRE_DISPLAY
    if (role == Role::Post && ! postAppMountAttempted)
    {
        postAppMountAttempted = true;
        postAppPort = hypha::app_compare::makeVerifiedMacPostAppProductPort (appRefOutput);
    }
    if (role == Role::Post && postAppPort)
        postAppPort->observeHost ({hostProcessHeartbeatValue(),
                                  postAppReturnObserved.load (std::memory_order_acquire),
                                  postAppReturnCallback.load (std::memory_order_acquire),
                                  heartbeatLive()});
   #endif
    // B-126 + Logic stopped-state fix: non-RT enable poll on the message thread.
    if (! writesEnabled.load (std::memory_order_acquire)
        && enablePending.load (std::memory_order_acquire))
    {
        const int ticks = enableDelayTicks.load (std::memory_order_acquire);
        if (ticks > 0)
            enableDelayTicks.store (ticks - 1, std::memory_order_release);
        else
            enableWritesNow();
    }
    applyHeldFormatIfRecordReleased();
    serviceLocalBlindProductSession();
    serviceLiveContentTiming();
    serviceLiveMatchSpan();
    serviceLiveBlind();
    serviceLiveCompareMatch();
    // Observe topology independently of substitution permission, including after END.
    const bool tail = candidateTailPending(), peer = liveCompare.preparation.hasPeer();
    bool tailNeedsBound = false;
    if (tail && !peer)
    {
        const juce::ScopedTryLock ownership (handleLock);
        if (ownership.isLocked())
            if (const auto* observer = liveCompare.candidate.returnObserver.control())
            {
                hypha::live_compare::BlockClock now;
                now.wallNanos = hypha::live_compare::callbackWallNanos();
                tailNeedsBound = observer->unavailable (now);
            }
    }
    nativeHostContext.reaper.service (candidateMeasurementIsolated() || tail || role == Role::Pre || peer
        || liveCompare.sessionActive.load (std::memory_order_acquire), candidateReturning() || tailNeedsBound);
    if (nativeHostContext.reaper.needsService())
    {
        const auto current = nativeHostContext.reaper.currentW5Control (hypha::live_compare::callbackWallNanos());
        liveCompare.w5Watch.currentPdcControl.store (current, std::memory_order_release);
        if (role == Role::Pre)
            if (const auto owner = liveCompare.ring.borrowControl(); owner && owner->ring())
                owner->ring()->header.w5CurrentControl.store (current, std::memory_order_release);
    }
    serviceReferencePendingAudition();
    serviceReferenceTracking();
    serviceReferenceMetrics();
    if (writesEnabled.load (std::memory_order_acquire) && ! localBlindProductSession.needsService()
        && ! heldFormat.held && ! liveCompareNeedsService() && ! referencePendingAuditionNeedsService()
        && ! referenceTrackingNeedsService() && !nativeHostContext.reaper.needsService()
        && role != Role::Post && !metricChainDemand.local())
        stopTimer();
    else
    {
        // Reuse the processor's existing service timer, at 4 Hz for idle clock preparation.
        // An explicit audition/return or another pending workflow keeps its normal 20 Hz.
        const bool idleTiming = writesEnabled.load (std::memory_order_acquire) && ! heldFormat.held
            && ! localBlindProductSession.needsService() && ! referencePendingAuditionNeedsService()
            && ! liveCompare.sessionActive.load (std::memory_order_acquire)
            && ! liveCompare.completion.pending() && liveCompare.blindScope == 0
            && ! liveCompare.authority.restoring();
        const int interval = idleTiming && !nativeHostContext.reaper.monitoring() ? 250 : 50;
        if (getTimerInterval() != interval) startTimer (interval);
    }
}

bool KirinHyphaProcessorBase::referencePendingAuditionNeedsService() const
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // B／C を選んでいるあいだは、停止・シークで A に戻ったら戻せるよう回し続ける。
    return referenceAuditionController && (referenceAuditionController->pendingAuditionNeedsService()
                                           || referenceAuditionController->auditionHeld());
   #else
    return false;
   #endif
}

void KirinHyphaProcessorBase::serviceReferencePendingAudition()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (!referencePendingAuditionNeedsService()) return;
    if (!licenseIsOs()) { referenceAuditionController->suspendAudition(); return; }
    const bool live = heartbeatLive();
    const int slot = referenceAuditionController->pendingSlot();
    const int blocks = referenceAuditionController->pendingLiveWindowBlocks();
    const auto level = referenceAuditionController->pendingAuditionNeedsLevel()
        ? referenceLiveALevel (false, blocks, 0)
        : hypha::reference_audition::LiveALevel {};
    referenceAuditionController->servicePendingAudition (level.loudness, level.peak, live);
   #endif
}

bool KirinHyphaProcessorBase::referenceTrackingNeedsService() const
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    return referenceAuditionController && referenceAuditionController->trackingNeedsService();
   #else
    return false;
   #endif
}

// B・V を聴いているあいだ、1 秒ごとに A の直近 10 秒で gain を求め直す（Audio Thread で 50 ms の ramp）。
void KirinHyphaProcessorBase::serviceReferenceTracking()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (! referenceTrackingNeedsService())
    {
        referenceTrackingNextAtMs = now + hypha::reference_audition::trackingIntervalSeconds * 1000.0;
        return;
    }
    if (now < referenceTrackingNextAtMs) return;
    referenceTrackingNextAtMs = now + hypha::reference_audition::trackingIntervalSeconds * 1000.0;
    std::vector<KirinMeterHistoryEntry> history;
    if (! pollMeterHistory (KIRIN_METER_HISTORY_10_HZ, history, hypha::reference_audition::liveWindowBlocks,
                            hypha::reference_audition::liveWindowBlocks))
        return;
    referenceAuditionController->followAudition (history, referenceLiveALevel (true).peak);
   #endif
}
