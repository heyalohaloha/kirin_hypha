#include "PluginProcessor.h"
#include "HyphaMeasureLocalFile.h"
#include "reference_audition/ReferenceTrackingGain.h"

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

std::uint8_t KirinHyphaProcessorBase::measureViewState() const noexcept
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
        return kirin_hypha_measure_display_owner_state (measureDisplayOwner);
#endif
    return KIRIN_MEASURE_VIEW_UNKNOWN;
}

std::uint8_t KirinHyphaProcessorBase::pollMeasureSound (KirinMeasureSoundView& out) const noexcept
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
    {
        const juce::ScopedTryLock lock (handleLock);
        if (lock.isLocked() && hyphaHandle != nullptr)
            return kirin_hypha_poll_measure_sound (hyphaHandle, sizeof (out), &out);
    }
#else
    juce::ignoreUnused (out);
#endif
    return KIRIN_MEASURE_SOUND_UNAVAILABLE;
}

std::uint64_t KirinHyphaProcessorBase::measureAbResponseToken() noexcept
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
        return kirin_hypha_measure_ab_response_token (measureDisplayOwner);
#endif
    return 0;
}

bool KirinHyphaProcessorBase::pinMeasureAbResponse (std::uint64_t token, std::uint8_t slot) noexcept
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
        return kirin_hypha_measure_ab_pin_response (measureDisplayOwner, token, slot) != 0;
#else
    juce::ignoreUnused (token, slot);
#endif
    return false;
}

std::uint8_t KirinHyphaProcessorBase::readMeasureAbResponse (KirinMeasureAbView& out) const noexcept
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
        return kirin_hypha_measure_ab_response_view (measureDisplayOwner, sizeof (out), &out);
#endif
    out.a_count = out.b_count = out.current_count = out.a_label_len = out.b_label_len = 0;
    out.current_harmonics = out.a_harmonics = out.b_harmonics = {};
    return KIRIN_MEASURE_AB_UNAVAILABLE;
}

std::uint64_t KirinHyphaProcessorBase::measureFilePresentation() noexcept
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
        return kirin_hypha_measure_file_presentation_for_mode (measureDisplayOwner, measureModePreference());
#endif
    return 0;
}

std::uint8_t KirinHyphaProcessorBase::prepareMeasureFile (std::uint64_t presentation,
                                                        std::uint64_t& request)
{
    request = 0;
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
    {
        if (presentation == 0 || measureFilePresentation() != presentation)
            return KIRIN_MEASURE_FILE_STALE;
        return kirin_hypha_measure_file_prepare_checked (measureDisplayOwner, presentation, &request);
    }
#else
    juce::ignoreUnused (presentation);
#endif
    return 0;
}

void KirinHyphaProcessorBase::cancelMeasureFile (std::uint64_t request) noexcept
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
        kirin_hypha_measure_file_cancel (measureDisplayOwner, request);
#else
    juce::ignoreUnused (request);
#endif
}

std::uint8_t KirinHyphaProcessorBase::writeMeasureFile (std::uint64_t request, const juce::File& destination)
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
    {
        auto local = destination;
        return kirin_hypha_measure_file_write (measureDisplayOwner, request,
                                              hypha::measure_file::writeNewJson, &local);
    }
#else
    juce::ignoreUnused (request, destination);
#endif
    return KIRIN_MEASURE_FILE_STALE;
}

bool KirinHyphaProcessorBase::acceptsSignalPublication (
    const hypha::signal_measure::NativeCommand& command) const
{
    if (! command.expectedHost.complete() || outputStates() != 0)
        return false;
    const auto actual = hypha::host_identity::currentForMeasure (wrapperType == wrapperType_AAX);
    const auto& expected = command.expectedHost;
    return actual.complete() && actual.osBuild == expected.osBuild
        && actual.processArchitecture == expected.processArchitecture
        && actual.name == expected.name && actual.exactVersion == expected.exactVersion;
}

bool KirinHyphaProcessorBase::publishPreparedSignalPair (
    KirinHyphaProcessorBase& pre, KirinHyphaProcessorBase& post,
    std::unique_ptr<hypha::signal_measure::NativeCommand> preCommand,
    std::unique_ptr<hypha::signal_measure::NativeCommand> postCommand)
{
    if (! preCommand || ! postCommand || pre.role != Role::Pre || post.role != Role::Post
        || ! preCommand->lifetime || preCommand->lifetime != postCommand->lifetime
        || ! preCommand->renderAuthority || preCommand->renderAuthority != postCommand->renderAuthority
        || preCommand->plan != postCommand->plan || preCommand->preparation != postCommand->preparation
        || preCommand->exactPair != postCommand->exactPair
        || preCommand->confirmedBufferFrames != postCommand->confirmedBufferFrames
        || ! pre.acceptsSignalPublication (*preCommand) || ! post.acceptsSignalPublication (*postCommand))
        return false;
    preCommand->postSide = false;
    postCommand->postSide = true;
    if (! pre.signalMeasureCallback.canPrepare (*preCommand) || ! post.signalMeasureCallback.canPrepare (*postCommand))
        return false;
    const auto lifetime = preCommand->lifetime;
    if (! pre.signalMeasureCallback.publishPrepared (std::move (preCommand))
        || ! post.signalMeasureCallback.publishPrepared (std::move (postCommand)))
    {
        pre.signalMeasureCallback.discardUnpublished();
        post.signalMeasureCallback.discardUnpublished();
        return false;
    }
    lifetime->publishedTogether.store (true, std::memory_order_release);
    pre.requestServiceTimer();
    post.requestServiceTimer();
    return true;
}

bool KirinHyphaProcessorBase::signalUserCanStart() noexcept
{
    return role == Role::Post && outputStates() == 0 && signalMeasureCallback.controlReady();
}

bool KirinHyphaProcessorBase::handleSignalUserAction (
    hypha::signal_measure::NativeCallback::UserAction action, std::uint64_t expectedGeneration) noexcept
{
    using Action = hypha::signal_measure::NativeCallback::UserAction;
    if (role != Role::Post || expectedGeneration == 0 || expectedGeneration != signalUserGeneration()) return false;
    if (action == Action::start)
    {
        if (! signalUserCanStart() || signalUserPressSequence == UINT64_MAX)
            return false;
        return signalMeasureCallback.userAction (action, ++signalUserPressSequence);
    }
    // Stop/release requests are allowed even while our output is held.
    return signalMeasureCallback.userAction (action, 0);
}

void KirinHyphaProcessorBase::timerCallback()
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (role == Role::Post && !measureDisplayOwnerInitialised)
    {
        measureDisplayOwnerInitialised = true;
        measureDisplayOwner = kirin_hypha_measure_display_owner_create();
    }
    if (measureDisplayOwner != nullptr)
        kirin_hypha_measure_display_owner_service (measureDisplayOwner);
#endif
    // PRE variants also observe the shared reclaim and retire their own slot.
    if (signalMeasureCallback.hasPrepared()) signalMeasureCallback.serviceOwner();
    signalMeasureCallback.collect();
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
    if (role == Role::Post && referenceComparePendingClear) clearReferenceCompareWatch();
    if (role == Role::Post && !referenceLuAllowed()) serviceReferenceLu (nullptr);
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
