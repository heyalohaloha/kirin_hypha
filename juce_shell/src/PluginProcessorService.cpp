#include "PluginProcessor.h"
#include "signal/ProductBlockMessage.h"
#include "signal/StoppedAuMeasurePolling.h"
#include "HostExecutableIdentity.h"
#include "HyphaMeasureFileWorker.h"
#include "signal/ProductFile.h"
#include "MeasureAutoBackupService.h"
#include "reference_audition/ReferenceTrackingGain.h"
#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) \
    && defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET) && ! KIRIN_HYPHA_PRE_DISPLAY
 #if defined (__APPLE__)
  #include "app_compare/PostHelperMacProductPortFactory.h"
 #else
  #include "app_compare/PostAppWinProductOwner.h"
 #endif
#endif

#if ! defined (KIRIN_HYPHA_U07Q)
namespace
{
    // All reads and writes are on this plug-in process's message thread. PRE
    // accepts only its own observed clock; this counter supplies no evidence.
    unsigned visibleStoppedAuPreparations = 0;
}
void KirinHyphaProcessorBase::setStoppedAuMeasurePreparationVisible (bool& lease, bool visible)
{
    const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    if (manager == nullptr || ! manager->isThisTheMessageThread()) return;
    const bool want = visible && role == Role::Post && wrapperType == wrapperType_AudioUnit;
    if (want == lease) return;
    if (want) ++visibleStoppedAuPreparations;
    else if (visibleStoppedAuPreparations) --visibleStoppedAuPreparations;
    lease = want;
    if (want) requestServiceTimer();
}
#endif
void KirinHyphaProcessorBase::requestServiceTimer()
{
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager == nullptr || ! manager->isThisTheMessageThread())
        triggerAsyncUpdate();
    else if (hypha::signal_product::serviceTimerNeeds50msWake (getTimerInterval()))
        startTimer (50);
}
void KirinHyphaProcessorBase::handleAsyncUpdate()
{
    if (hypha::signal_product::serviceTimerNeeds50msWake (getTimerInterval())) startTimer (50);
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

hypha::analysis_presentation::Status KirinHyphaProcessorBase::pollMeasureSoundTyped (
    KirinMeasureSoundView& out, bool finish, bool& accepted, std::uint8_t& state) noexcept
{
    using Status = hypha::analysis_presentation::Status;
    const auto convert = [] (std::uint8_t value) {
        switch(value) {
            case KIRIN_PRESENTATION_READY: return Status::ready;
            case KIRIN_PRESENTATION_BUSY: return Status::busy;
            case KIRIN_PRESENTATION_WRONG_SHAPE: return Status::wrongShape;
            default: return Status::missing;
        }
    };
    accepted = false;
    state = KIRIN_MEASURE_SOUND_UNAVAILABLE;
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
        const juce::ScopedTryLock pairLock (automaticPair.lock); // same order as pairWaitSnapshot
        const juce::ScopedTryLock lock (handleLock);
        if (! pairLock.isLocked() || ! lock.isLocked()) return Status::busy;
        if (hyphaHandle == nullptr || measurementFormatHeld()) return Status::missing;
        if (! sound || measureSoundOwner == nullptr)
            return convert (kirin_hypha_poll_measure_sound_result_typed (hyphaHandle, sizeof (out), &out, nullptr, nullptr, &state));

        const auto rate = preparedFormat.sampleRate;
        KirinMeasureSoundHost info { JucePlugin_VersionString, hostName.toRawUTF8(), wrapper,
            static_cast<std::uint32_t> (juce::jmax (0, getBlockSize())),
            rate >= 8000 && rate <= 384000 ? static_cast<std::uint32_t> (rate) : 0u, 0u };
        const auto read = convert (kirin_hypha_poll_measure_sound_result_typed (
            hyphaHandle, sizeof (out), &out, measureSoundOwner, &info, &state));
        if (read == Status::ready && state == KIRIN_MEASURE_SOUND_READY && info.accepted)
        {
            soundPairTicket = ticket;
            soundFormat = format;
            accepted = true;
            soundPairStamp = measurePairStamp();
            soundResultContext = { juce::String(), hostName,
                wrapper == 1u ? "AU" : wrapper == 2u ? "VST3" : wrapper == 3u ? "AAX" : "",
                info.sample_rate != 0 ? juce::String (info.sample_rate) + " Hz" : juce::String(),
                info.buffer_frames != 0 ? juce::String (info.buffer_frames) + " samples" : juce::String() };
        }
        return read;
    }
#else
    juce::ignoreUnused (out, finish);
#endif
    return Status::missing;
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
        if (mode == 2u && (! productSnapshot.signal.standaloneReceipt || signalFileRevision != productRevision
            || signalFilePair != restoreOrPairTicket() || liveCompare.authority.restoring()
            || signalFileFormat != liveCompare.resultFormat.number.load (std::memory_order_acquire)
            || candidateMeasurementIsolated() || measurementFormatHeld())) return 0;
        const auto& view = productSnapshot.automatic;
        if (mode == 0u && (! autoResultContextCurrent (true) || ! view.run || ! view.measured || view.fileToken != token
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

juce::StringArray KirinHyphaProcessorBase::measureResultContext (std::uint64_t presentation)
{
    juce::StringArray context;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (presentation != 0 && measureFilePresentation() != presentation) return context;
    // AUTO and SIGNAL name their DAW conditions with the plan; SOUND keeps them here.
    const bool sound = presentation != 0 && measureModePreference() == 1u;
    if (sound) context = soundResultContext;
    while (context.size() < 5) context.add ({});
    const auto ms = presentation != 0 ? kirin_hypha_measure_result_time_ms (measureFileOwner(), presentation) : 0;
    if (ms != 0 && ms <= 253402300799999ULL)
        context.set (0, juce::Time (static_cast<juce::int64> (ms)).formatted ("%Y-%m-%d %H:%M:%S"));
    if (sound) context.addArray (soundPairStamp);
    else if (presentation == 0) context.addArray (measurePairStamp());
   #else
    juce::ignoreUnused (presentation);
   #endif
    return context;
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

std::uint8_t KirinHyphaProcessorBase::freezeMeasureFile (std::uint64_t request, std::uint64_t presentation,
                                                         hypha::measure_file::FrozenMeasureFile& frozen)
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    frozen = {};
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread() && role == Role::Post)
    {
        if (presentation == 0 || measureFilePresentation() != presentation)
        {
            cancelMeasureFile (request);
            return KIRIN_MEASURE_FILE_STALE;
        }
        // An accepted buffer is not a written file. Preserve owner and ticket
        // validation here, but never use a path or disk writer from this thread.
        if (measureModePreference() == 0u)
            return hypha::signal_product::kirin_hypha_measure_auto_write (measureFileOwner(), request,
                hypha::measure_file::FrozenMeasureFile::captureAuto, &frozen);
        return kirin_hypha_measure_file_write (measureFileOwner(), request,
            hypha::measure_file::FrozenMeasureFile::captureResult, &frozen);
    }
#else
    juce::ignoreUnused (request, presentation, frozen);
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

bool KirinHyphaProcessorBase::stopSignalFromPre (std::uint64_t generation) noexcept
{
    if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        role == Role::Pre && manager != nullptr && manager->isThisTheMessageThread())
        return signalMeasureCallback.stopFromPre (generation);
    return false;
}

bool KirinHyphaProcessorBase::signalUserCanStart() noexcept
{
   #if JUCE_MAC && ! defined (KIRIN_HYPHA_U07Q)
    if (wrapperType == wrapperType_AudioUnit)
        if (const auto* observed = signalProductTransientBlock(); observed
            && std::strcmp (observed, hypha::signal_product::logicStoppedRouteBlock) == 0)
            return false;
   #endif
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
        || (expectedGeneration == 0 && action != Action::releaseQuietTail) || expectedGeneration != signalUserGeneration()) return false;
    if (action == Action::start)
    {
        if (! signalUserCanStart() || signalUserPressSequence == UINT64_MAX)
        {
           #if ! defined (KIRIN_HYPHA_U07Q)
            // This click may retire a revoked POST lease; it never starts a run while muted.
            if (signalMeasureCallback.requestNextAfterHeld()) requestServiceTimer();
           #endif
            return false;
        }
   #if defined (KIRIN_HYPHA_U07Q)
        return qualification.start (*this, signalMeasureCallback, ++signalUserPressSequence);
   #else
        hypha::local_blind::ExactPairBinding pair;
        const bool known = localBlindPairBinding (pair);
        if (! known || ! signalMeasureCallback.preparedFor (pair.generation, pair.preInstanceId.c_str()))
        {
            // Another PRE, or none, by now: withdraw what was prepared. Only unreadable: press again.
            if (known) signalMeasureCallback.invalidateForNativeRelease (SignalEnd::pairChanged);
            requestServiceTimer();
            return false;
        }
        return signalMeasureCallback.userAction (action, ++signalUserPressSequence);
   #endif
    }
   #if defined (KIRIN_HYPHA_U07Q)
    if (action == Action::stop) qualification.stop();
   #endif
    // Stop/release requests are allowed even while our output is held.
    const auto accepted = signalMeasureCallback.userAction (action, 0);
   #if ! defined (KIRIN_HYPHA_U07Q) && ! KIRIN_HYPHA_PRE_DISPLAY
    endLogicAutoControl (expectedGeneration, action == Action::releaseQuietTail, accepted);
    if (accepted && action == Action::stop)
    {
        const auto mode = measureModePreference();
        if (mode == 0u) signalMeasureCallback.rememberFileStop();
        else if (mode == 2u && productSnapshot.signal.acceptsStopGeneration (expectedGeneration))
            productSnapshot.signal.takeStopGeneration = expectedGeneration;
    }
   #endif
    return accepted;
}

#include "PluginProcessorServiceTimerPart.h"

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
    if (!referencePendingAuditionNeedsService())
    { if (referenceAuditionController) referenceAuditionController->serviceRefusals(); return; }
    if (!licenseIsOs()) { referenceAuditionController->suspendAudition(); return; }
    const bool live = heartbeatLive();
    const int role = referenceAuditionController->pendingSlot(); // before its window is asked for
    const int blocks = referenceAuditionController->pendingLiveWindowBlocks();
    const auto level = referenceAuditionController->pendingAuditionNeedsLevel()
        ? referenceLiveALevel (false, blocks, 0)
        : hypha::reference_audition::LiveALevel {};
    referenceAuditionController->servicePendingAudition (level.loudness, level.peak, live,
        juce::Time::getMillisecondCounterHiRes() * 0.001, role);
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
    // Tracking already has its gated history. This second observation supplies
    // only the current peak, not another window read or a retry on the UI thread.
    referenceAuditionController->followAudition (history, referenceCurrentALevel().peak);
   #endif
}
