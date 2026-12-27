void KirinHyphaProcessorBase::timerCallback()
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (role == Role::Post && !measureDisplayOwnerInitialised)
    {
        measureDisplayOwnerInitialised = true;
        measureDisplayOwner = kirin_hypha_measure_display_owner_create();
        measureSoundOwner = kirin_hypha_measure_display_owner_create();
    }
    if (measureDisplayOwner != nullptr)
        kirin_hypha_measure_display_owner_service (measureDisplayOwner);
#endif
    // Both direct message-thread scheduling and async scheduling reach this
    // callback. Do not tie the one-shot POST binding to only the async path.
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) \
       && defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET) && ! KIRIN_HYPHA_PRE_DISPLAY
    #if defined (__APPLE__)
    if (role == Role::Post && ! postAppMountAttempted)
    {
        postAppMountAttempted = true;
        postAppPort = hypha::app_compare::makeVerifiedMacPostAppProductPort (appRefOutput);
    }
    #else
    if (role == Role::Post && ! postAppMountAttempted)
    {
        postAppMountAttempted = true;
        postAppPort = std::make_unique<hypha::app_compare::PostAppWinProductOwner> (
            appRefOutput,
            [this] { return meterContextPreference() == hypha::meter_context::MeterContext::twoMix; });
    }
    #endif
    if (role == Role::Post && postAppPort)
    {
        // Bind worker retirements and confirmed replacements on the control thread.
        if (postAppPort->authenticatedProduct())
            refreshPostAppReturn (postAppPort->snapshot());
        postAppPort->observeHost (currentPostAppHostFacts());
    }
   #endif
    // PRE variants also observe the shared reclaim and retire their own slot.
    // Before the SIGNAL service: REAPER's stop witness expires without this read.
    const bool reaperStopWatch = nativeHostContext.reaper.serviceTransport();
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.service (*this, signalMeasureCallback);
   #else
    serviceProductSignal();
    #if ! KIRIN_HYPHA_PRE_DISPLAY
    serviceAutoResultBackup();
    #endif
   #endif
    signalMeasureCallback.collect();
    // B-126 + Logic stopped-state fix: non-RT enable poll on the message thread.
    if (! writesEnabled.load (std::memory_order_acquire)
        && enablePending.load (std::memory_order_acquire))
    {
        const int ticks = enableDelayTicks.load (std::memory_order_acquire);
        if (ticks > 0)
            enableDelayTicks.store (ticks - 1, std::memory_order_release);
        else if (! savedStateMayStillArrive())
            enableWritesNow();
    }
    applyHeldFormatIfRecordReleased();
    retryPreRingPublication();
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
   #if defined (KIRIN_HYPHA_U07Q)
    const int period = qualification.reserved() ? 10 : reaperStopWatch ? 50 : 100;
    if (getTimerInterval() != period) startTimer (period);
   #else
    if (writesEnabled.load (std::memory_order_acquire) && ! localBlindProductSession.needsService()
        && ! measurementFormatHeld() && ! liveCompareNeedsService() && ! referencePendingAuditionNeedsService()
        && ! referenceTrackingNeedsService() && !nativeHostContext.reaper.needsService()
        && role != Role::Post && !metricChainDemand.local() && ! signalMeasureCallback.needsService()
        && ! liveCompare.preRingMissing.load (std::memory_order_acquire))
        stopTimer();
    else
    {
        // Reuse the processor's existing service timer, at 4 Hz for idle clock preparation.
        // An explicit audition/return or another pending workflow keeps its normal 20 Hz.
        const bool idleTiming = writesEnabled.load (std::memory_order_acquire) && ! measurementFormatHeld()
            && ! localBlindProductSession.needsService() && ! referencePendingAuditionNeedsService()
            && ! liveCompare.sessionActive.load (std::memory_order_acquire)
            && ! liveCompare.completion.pending() && liveCompare.blindScope == 0
            && ! liveCompare.authority.restoring();
        const int interval = hypha::signal_product::stoppedAuMeasurePollingMs (
            signalMeasureCallback.hasPrepared(), idleTiming, reaperStopWatch || nativeHostContext.reaper.monitoring(),
            wrapperType == wrapperType_AudioUnit, visibleStoppedAuPreparations != 0);
        if (getTimerInterval() != interval) startTimer (interval);
    }
   #endif
}
