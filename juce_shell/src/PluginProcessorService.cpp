#include "PluginProcessor.h"
#include "HostExecutableIdentity.h"
#include "HyphaMeasureLocalFile.h"
#include "signal/ProductFile.h"
#include "reference_audition/ReferenceTrackingGain.h"
#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) \
    && defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET) && ! KIRIN_HYPHA_PRE_DISPLAY
 #if defined (__APPLE__)
  #include "app_compare/PostHelperMacProductPortFactory.h"
 #else
  #include "app_compare/PostAppWinProductOwner.h"
 #endif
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

std::uint8_t KirinHyphaProcessorBase::measureViewState() const noexcept
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
        return kirin_hypha_measure_display_owner_state (measureDisplayOwner);
#endif
    return KIRIN_MEASURE_VIEW_UNKNOWN;
}

std::uint8_t KirinHyphaProcessorBase::pollMeasureSound (
    KirinMeasureSoundView& out, bool finish, bool& accepted) noexcept
{
    accepted = false;
#if ! KIRIN_HYPHA_PRE_DISPLAY
    auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
    {
        const auto ticket = restoreOrPairTicket();
        const auto format = liveCompare.formatGeneration.load (std::memory_order_acquire);
        const bool sound = finish && measureModePreference() == 1u && ! candidateMeasurementIsolated()
            && ! liveCompare.authority.restoring() && ! measurementFormatHeld() && ! isNonRealtime();
        // JUCE does not know newer hosts (Studio Pro 8 saved "Unknown", 12-18): name the main executable then.
        static const juce::String hostName = []
        {
            const juce::String described = juce::PluginHostType().getHostDescription();
            if (described != "Unknown") return described;
            const auto executable = hypha::host_identity::current().name;
            return executable.isNotEmpty() ? executable : described;
        }();
        const auto wrapper = wrapperType == wrapperType_AudioUnit ? 1u
            : wrapperType == wrapperType_VST3 ? 2u : wrapperType == wrapperType_AAX ? 3u : 0u;
        const juce::ScopedTryLock lock (handleLock);
        if (! lock.isLocked() || hyphaHandle == nullptr) return KIRIN_MEASURE_SOUND_UNAVAILABLE;
        if (! sound || measureSoundOwner == nullptr)
            return kirin_hypha_poll_measure_sound (hyphaHandle, sizeof (out), &out);

        const auto rate = preparedFormat.sampleRate;
        KirinMeasureSoundHost info { JucePlugin_VersionString, hostName.toRawUTF8(), wrapper,
            static_cast<std::uint32_t> (juce::jmax (0, getBlockSize())),
            rate >= 8000 && rate <= 384000 ? static_cast<std::uint32_t> (rate) : 0u, 0u };
        const auto state = kirin_hypha_poll_measure_sound_result (
            hyphaHandle, sizeof (out), &out, measureSoundOwner, &info);
        if (state == KIRIN_MEASURE_SOUND_READY && info.accepted)
        {
            soundPairTicket = ticket;
            soundFormat = format;
            accepted = true;
        }
        return state;
    }
#else
    juce::ignoreUnused (out, finish);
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
    {
        const auto mode = measureModePreference();
        if (mode == 1u && (soundPairTicket != restoreOrPairTicket() || liveCompare.authority.restoring()
            || soundFormat != liveCompare.formatGeneration.load (std::memory_order_acquire)
            || candidateMeasurementIsolated() || measurementFormatHeld()))
            return 0;
        const auto token = kirin_hypha_measure_file_presentation_for_mode (measureFileOwner(), mode);
       #if ! defined (KIRIN_HYPHA_U07Q)
        const auto& view = productSnapshot.automatic;
        if (mode == 0u && (! view.run || ! view.measured || view.fileToken != token
            || ! hypha::signal_product::kirin_hypha_auto_matches (measureFileOwner(), token, view.run))) return 0;
       #endif
        return token;
    }
#endif
    return 0;
}

juce::String KirinHyphaProcessorBase::measureResultTime (std::uint64_t presentation) noexcept
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (presentation != 0 && measureFilePresentation() == presentation)
    {
        const auto ms = kirin_hypha_measure_result_time_ms (measureFileOwner(), presentation);
        if (ms != 0 && ms <= 253402300799999ULL)
            return juce::Time (static_cast<juce::int64> (ms)).formatted ("%H:%M:%S");
    }
   #else
    juce::ignoreUnused (presentation);
   #endif
    return {};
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
        return kirin_hypha_measure_file_prepare_checked (measureFileOwner(), presentation, &request);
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
    {
        // Request IDs are unique across owners. A mode switch may precede cancellation.
        kirin_hypha_measure_file_cancel (measureDisplayOwner, request);
        kirin_hypha_measure_file_cancel (measureSoundOwner, request);
    }
#else
    juce::ignoreUnused (request);
#endif
}

std::uint8_t KirinHyphaProcessorBase::writeMeasureFile (std::uint64_t request, std::uint64_t presentation,
                                                       const juce::File& destination)
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
    {
        if (presentation == 0 || measureFilePresentation() != presentation)
        {
            cancelMeasureFile (request);
            return KIRIN_MEASURE_FILE_STALE;
        }
        auto local = destination;
        if (measureModePreference() == 0u)
            return hypha::signal_product::kirin_hypha_measure_auto_write (measureFileOwner(), request,
                                                        hypha::measure_file::writeNewAuto, &local);
        return kirin_hypha_measure_file_write (measureFileOwner(), request,
                                              hypha::measure_file::writeNewMeasureResult, &local);
    }
#else
    juce::ignoreUnused (request, presentation, destination);
#endif
    return KIRIN_MEASURE_FILE_STALE;
}

hypha::signal_measure::NativeCallback::PreReadout KirinHyphaProcessorBase::signalPreReadout() noexcept
{
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        role == Role::Pre && manager != nullptr && manager->isThisTheMessageThread())
        return signalMeasureCallback.preReadout (hypha::live_compare::callbackWallNanos());
    return {};
}

void KirinHyphaProcessorBase::stopSignalFromPre (std::uint64_t generation) noexcept
{
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        role == Role::Pre && manager != nullptr && manager->isThisTheMessageThread())
        signalMeasureCallback.stopFromPre (generation);
}

bool KirinHyphaProcessorBase::signalUserCanStart() noexcept
{
    return role == Role::Post
       #if defined (KIRIN_HYPHA_U07Q)
        && measureModePreference() == 2u
        && qualification.ready()
        && (outputStates() & ~hypha::output_owner::bit (hypha::output_owner::State::signalMeasure)) == 0
       #else
        && writesEnabled.load() && ! productRequested
        && (measureModePreference() == 0u
            || (measureModePreference() == 2u && productPlan && productPlan->usable() && ! productPlan->passive()))
        && signalMeasureCallback.matchesRequest (measureModePreference() == 0u, productRevision)
        && outputStates() == 0
       #endif
        && signalMeasureCallback.controlReady();
}

bool KirinHyphaProcessorBase::handleSignalUserAction (
    hypha::signal_measure::NativeCallback::UserAction action, std::uint64_t expectedGeneration) noexcept
{
    using Action = hypha::signal_measure::NativeCallback::UserAction;
    auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (manager == nullptr || ! manager->isThisTheMessageThread() || role != Role::Post
        || expectedGeneration == 0 || expectedGeneration != signalUserGeneration()) return false;
    if (action == Action::start)
    {
        if (! signalUserCanStart() || signalUserPressSequence == UINT64_MAX)
            return false;
   #if defined (KIRIN_HYPHA_U07Q)
        return qualification.start (*this, signalMeasureCallback, ++signalUserPressSequence);
   #else
        return signalMeasureCallback.userAction (action, ++signalUserPressSequence);
   #endif
    }
   #if defined (KIRIN_HYPHA_U07Q)
    if (action == Action::stop) qualification.stop();
   #endif
    // Stop/release requests are allowed even while our output is held.
    const auto accepted = signalMeasureCallback.userAction (action, 0);
   #if ! defined (KIRIN_HYPHA_U07Q) && ! KIRIN_HYPHA_PRE_DISPLAY
    if (accepted && action == Action::stop && measureModePreference() == 0u) signalMeasureCallback.rememberFileStop();
   #endif
    return accepted;
}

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
            appRefOutput, [this] { return getSampleRate(); });
    }
    #endif
    if (role == Role::Post && postAppPort)
        postAppPort->observeHost (currentPostAppHostFacts());
   #endif
    // PRE variants also observe the shared reclaim and retire their own slot.
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.service (*this, signalMeasureCallback);
   #else
    serviceProductSignal();
   #endif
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
   #if defined (KIRIN_HYPHA_U07Q)
    const int period = qualification.reserved() ? 10 : 100;
    if (getTimerInterval() != period) startTimer (period);
   #else
    if (writesEnabled.load (std::memory_order_acquire) && ! localBlindProductSession.needsService()
        && ! heldFormat.held && ! liveCompareNeedsService() && ! referencePendingAuditionNeedsService()
        && ! referenceTrackingNeedsService() && !nativeHostContext.reaper.needsService()
        && role != Role::Post && !metricChainDemand.local() && ! signalMeasureCallback.needsService())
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
        const int interval = signalMeasureCallback.hasPrepared() ? 10
                           : idleTiming && !nativeHostContext.reaper.monitoring() ? 250 : 50;
        if (getTimerInterval() != interval) startTimer (interval);
    }
   #endif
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
