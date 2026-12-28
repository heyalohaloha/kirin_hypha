#include "kirin_hypha_reference_capture_ffi.h"
#include "PluginProcessor.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY && ! defined (KIRIN_HYPHA_U07Q)
 #include "MeasureBackupWorker.h"
#endif

KirinHyphaProcessorBase::~KirinHyphaProcessorBase()
{
    signalMeasureCallback.invalidateForNativeRelease (SignalEnd::destroyed);
    cancelPendingUpdate();
    stopTimer(); // Stop the non-RT enable poll before teardown.
#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) \
    && defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET) && ! KIRIN_HYPHA_PRE_DISPLAY
    postAppPort.reset(); // host is quiescent; release verified worker before appRefOutput
#endif
    localBlindCapture.stop();
#if ! KIRIN_HYPHA_PRE_DISPLAY
    kirin_hypha_measure_display_owner_destroy (measureDisplayOwner);
    measureDisplayOwner = nullptr;
    kirin_hypha_measure_display_owner_destroy (measureSoundOwner);
    measureSoundOwner = nullptr;
    referenceAuditionController.reset();
#endif
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    preDisplayController.reset();
#endif
    const juce::ScopedLock sl (handleLock);
    // The host has quiesced callbacks for destruction. Retire the C++ PRE mapping before the
    // Rust engine releases its identity claim, so a new owner can create the same ring at once.
    stopLiveCompareForFormatChange();
    // A format change keeps POST's drain receipt and exclusion; final destruction has no future callback.
    if (liveCompare.candidate.scope != 0) releaseLocalBlindProductScope (liveCompare.candidate.scope);
    liveCompare.ring.retire();
    const bool collected = liveCompare.ring.collect();
    jassert (collected && ! liveCompare.ring.hasStorage());
    juce::ignoreUnused (collected);
    preparedProductMode.store (static_cast<uint8_t> (kirin::PreparedProductMode::none), std::memory_order_release);
    if (hyphaHandle != nullptr)
    {
        if (role == Role::Post)
        {
            kirin_hypha_set_spectrum_visible (hyphaHandle, false);
            kirin_hypha_set_attack_enabled (hyphaHandle, false);
        }
        kirin_hypha_destroy (replaceEngine (nullptr));
        analysisApplication.engineDestroyed();
    }
}

// Called with handleLock held. Returns the engine that was in use, for its owner to destroy.
KirinHypha* KirinHyphaProcessorBase::replaceEngine (KirinHypha* next) noexcept
{
    const juce::ScopedLock swap (engineSwapLock);
    return std::exchange (hyphaHandle, next);
}

void KirinHyphaProcessorBase::holdReferenceForFormatChange (bool changing) noexcept
{
    {
        const juce::ScopedLock engine (engineSwapLock);
        referenceFormatChanging = changing;
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // Outside the engine lock: the Reference takes its own locks first and that one after them.
    if (referenceAuditionController != nullptr) referenceAuditionController->holdForFormatChange (changing);
   #endif
}

// The timer's attempt is over. After a rebuild enableWritesNow() configures the Reference and starts the services
// again. An attempt that changed nothing gives back the Reference and the capture here; one that released the hold
// because the engine fits restarts every service that was stopped for it.
void KirinHyphaProcessorBase::endFormatAttempt (bool releasedHold)
{
    // Under the owner's lock: a native prepare's own hold is never given back from here.
    const juce::ScopedLock services (formatServicesLock);
    const juce::ScopedLock owner (handleLock);
    if (! writesEnabled.load (std::memory_order_acquire)) return;
    holdReferenceForFormatChange (false);
    if (releasedHold && ! heldFormat.held)
        startPreparedFormatServices();
    else
        startLocalBlindCaptureForPreparedFormat();
}

// Called by the Reference while it holds its own locks. Never handleLock: its owner may be entering the Reference.
bool KirinHyphaProcessorBase::setReferenceAuditionGate (bool active)
{
    const juce::ScopedLock engine (engineSwapLock);
    return hyphaHandle != nullptr && ! (active && referenceFormatChanging)
        && kirin_hypha_set_reference_audition_active (hyphaHandle, active);
}
bool KirinHyphaProcessorBase::setVersionBlindExclusion (bool active)
{
    const juce::ScopedLock engine (engineSwapLock);
    return hyphaHandle != nullptr && kirin_hypha_set_version_blind_capture_exclusion (hyphaHandle, active);
}

#if ! defined (KIRIN_HYPHA_U07Q)
// Moved from PluginProcessor.cpp (line budget): bypass and release end the host timing run.
void KirinHyphaProcessorBase::retireHostTiming() noexcept
{
    nativeHostContext.reaper.invalidateForBypass();
    // POST can still see PRE's last timing header before the service timer
    // withdraws its PDC token. End that run now, even with no PCM demand.
    if (role == Role::Pre)
        liveCompare.ring.withRealtime ([this] (auto& mapping) noexcept {
            if (auto* ring = mapping.ring())
                liveCompare.feeder.feed (*ring, {}, nullptr, 0);
        });
}
#endif
