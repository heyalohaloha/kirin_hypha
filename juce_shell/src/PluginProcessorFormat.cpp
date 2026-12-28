#include "PluginProcessor.h"
#include "HyphaHostBlockGeometry.h"
#include "HeldFormatTimerResources.h"
#include "IngressScratchPreparation.h"
#include "ChannelRoles.h"
#include "kirin_hypha_watch_metadata.h"
#include "live_compare/CallbackWallClock.h"

extern "C" std::uint64_t hyphaWatchVuClock() noexcept
{ return hypha::live_compare::callbackWallNanos(); }
#include "PluginEditor.h"
#include "HyphaChainClockPolicy.h"
#include "HyphaLiveCompareClockPolicy.h"
#include "live_compare/CandidateEngineHold.h"

// Format binding: which audio format the Rust engine is built for, and what happens when the host
// negotiates a different one. Split out of PluginProcessor.cpp in B-961, when an incompatible
// re-prepare during Record stopped being forgotten (棚卸し §16.4). The decision itself lives in
// PreparedFormat.h so it can be tested without a host.

namespace
{
    // Logic stopped-state fix: expose Inactive PRE/POST presence without waiting for the first audio callback.
    // The 50 ms Timer grants a bounded state-restore window before enabling from prepareToPlay.
    constexpr int kPrepareEnableDelayTicks = 10;
    // B-125 (b): prealloc-max headroom (frames). The interleave scratch is sized in
    // prepareToPlay to max(maximumExpectedSamplesPerBlock, this) frames so that realistic
    // variable / offline-render blocks larger than the realtime-declared block are still
    // measured without a (non-RT-safe) reallocation on the audio thread. Hosts can deliver
    // offline / freeze / bounce blocks well above the realtime maximum; 262144 frames
    // (~5.46 s @ 48 kHz) absorbs large offline chunks while keeping the one-time, non-RT
    // prepareToPlay allocation bounded at 262144 * numCh * sizeof(float) (≈2 MB stereo).
    // Pathological blocks beyond this ceiling are not reallocated; their frames are counted as
    // oversized drops (B-125 (c) / kirin_hypha_note_oversized_drop) while audio passes through.
} // namespace

void KirinHyphaProcessorBase::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    {
        // One owner stops and restarts what a format change ends: this prepare, or the timer's attempt, never both.
        const juce::ScopedLock services (formatServicesLock);
        prepareEngineForHost (sampleRate, samplesPerBlock);
    }
    // The POST registry must also service a former project's revoked owner
    // without an editor. Reuse the existing message-thread timer wake.
    if (role == Role::Post) requestServiceTimer();
}

struct KirinHyphaProcessorBase::HeldTimerPreparation
{
    const KirinHypha* previous = nullptr; // comparison only outside the fence; never dereference
    std::uint64_t generation = 0;
    kirin::HeldFormat request;
    juce::AudioChannelSet layout;
    bool useDouble = false, rebuild = false, applied = false;
    int channels = 0, frames = 0;
    uint8_t license = 0; // read from disk before the fence; never under the callback lock
    std::vector<uint8_t> roles, displacedRoles;
    std::vector<float> interleaved, precision;
    hypha::live_compare_clock_policy::Certificate liveClock;
    hypha::held_format::DetachedEngine<KirinHypha, decltype (&kirin_hypha_destroy)> engines {
        &kirin_hypha_destroy
    };
};

void KirinHyphaProcessorBase::prepareEngineForHost (double sampleRate, int samplesPerBlock,
                                                   HeldTimerPreparation* staged)
{
    // The native caller keeps its host-quiescent path. The timer comes with the callback fence and both engine
    // locks held and everything checked, so nothing below may wait for another thread when staged is set.
    if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
    // A native re-prepare revokes SIGNAL even when Record keeps the same Rust engine.
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.invalidate();
   #endif
    signalMeasureCallback.invalidateForNativeRelease (SignalEnd::formatChange);
    const int numCh = staged ? staged->channels : getTotalNumInputChannels();
    const int maxFrames = staged ? staged->frames : hypha::preparedHostBlockFrames (samplesPerBlock);
    if (staged)
    {
        interleaveScratch.swap (staged->interleaved);
        scratchCapacitySamples = interleaveScratch.size();
        precisionScratch.swap (staged->precision);
        precisionPointers.fill (nullptr);
        precisionView.setDataToReferTo (precisionPointers.data(), 0, 0);
        precisionScratchFrames = precisionScratch.empty() ? 0 : maxFrames;
        precisionScratchChannels = precisionScratch.empty() ? 0 : numCh;
        for (int ch = 0; ch < precisionScratchChannels; ++ch)
            precisionPointers[static_cast<size_t> (ch)] = precisionScratch.data() + static_cast<size_t> (ch) * static_cast<size_t> (maxFrames);
    }
    else
    {
        // Native prepare retains its bounded prealloc-max path and scratch reuse.
        hypha::prepareIngressScratch (interleaveScratch, (size_t) maxFrames * (size_t) juce::jmax (1, numCh));
        scratchCapacitySamples = interleaveScratch.size();
        preparePrecisionScratch (maxFrames, numCh);
    }
    const auto nativeRoles = staged ? std::vector<uint8_t> {} : kirin::channelRoles (getChannelLayoutOfBus (true, 0));
    const auto& roles = staged ? staged->roles : nativeRoles;
    const auto liveClock = staged ? staged->liveClock : hypha::live_compare_clock_policy::current (wrapperType, sampleRate);
    liveCompare.clockAuthority = static_cast<std::uint8_t> (liveClock.authority);
    liveCompare.maximumDelaySamples = liveClock.maximumDelaySamples;
    hostClockContinuity.reset(); // native prepare or timer with callback fence
    liveCompare.formatGeneration.fetch_add (1, std::memory_order_release);
    liveCompare.resultFormat.prepared (sampleRate, roles, samplesPerBlock); // native and timer (staged) alike
    nativeHostContext.reaper.prepare (liveClock.authority == hypha::live_compare::ClockAuthority::certifiedProject);
    if (nativeHostContext.reaper.needsService()) requestServiceTimer();
    const bool keptForRecord = ! staged && stopLocalBlindCaptureForFormatChange (sampleRate, roles);
    const juce::ScopedLock sl (handleLock);
    // Neither display tap depends on the maximum block size. During AU playback
    // let the next input block check the actual position, reset and gap evidence.
    const bool continuingAu = wrapperType == wrapperType_AudioUnit && ! isNonRealtime()
        && hyphaHandle != nullptr && ! heldFormat.held && preparedFormat.matches (sampleRate, roles)
        && lastProcessHadPosition && lastMeasurementTimelineActive.load (std::memory_order_acquire);
    if (! continuingAu)
    {
        liveInputPresent.store (false, std::memory_order_relaxed); // new audio, not an old input lamp
        vuLiveTap.prepare (sampleRate, maxFrames);
        spaceLiveTap.prepare (sampleRate);
    }
    // The timer has done this before its fence: the Watch writer holds the same mutex.
    if (hyphaHandle != nullptr && staged == nullptr) kirin_hypha_watch_retire_format_observations (hyphaHandle);
    // The estimate and its publication share this non-RT lock: a new epoch cannot expose old PCM.
    if (! preparedFormat.matches (sampleRate, roles))
    {
        liveCompare.alignFormat.fetch_add (1, std::memory_order_acq_rel);
        liveCompare.candidate.returnContext.fetch_add (1, std::memory_order_acq_rel); // old-rate settling never carries over
       #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
        if (hypha::live_compare::afterAlignFormatChangeForTest) hypha::live_compare::afterAlignFormatChangeForTest();
       #endif
    }
    normalizeSpectrumSelectionForInputChannels (numCh);
    // B-141: Studio One offline bounce re-prepares during Record. The block size
    // may change for render, but the user-visible Record state must not be thrown away, so the
    // same format reuses the engine. B-334: an incompatible one is not Stop authority while Record
    // is armed. B-961: it is held rather than dropped — see PreparedFormat.h.
    // Record may have ended since the capture was kept for it. This prepare still holds the format, so that the timer
    // stops the old capture before it binds the new one.
    const bool recording = hyphaHandle != nullptr && (keptForRecord || kirin_hypha_is_recording (hyphaHandle));
    // Every prepare (reused, held for Record or rebuilt) ends the APP's view of the old one (v392m).
    const auto markAppPrepare = [this]
    {
        preparedFormat.generation = hyphaHandle != nullptr ? liveCompare.formatGeneration.load (std::memory_order_acquire) : 0;
        preparedFormat.callbackBoundary = hostProcessHeartbeatValue();
       #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
        if (role == Role::Post)
        {
            postAppNativeAudition.clear();
            appRefOutput.noteHostBlockWithoutApp();
        }
       #endif
    };
    switch (kirin::decidePrepare (hyphaHandle != nullptr, recording, sampleRate, roles, preparedFormat))
    {
        case kirin::PrepareAction::reuse:
            if (heldFormat.held)
            {
                // The newest native request replaces a temporary incompatible one. While
                // Record still owns the old route do not rejoin it across the missing span.
                if (recording) heldFormat.hold (sampleRate, samplesPerBlock);
                else
                {
                    if (staged == nullptr) selectReferenceA(); // the timer has ended it before its fence
                    stopLiveCompareForFormatChange (staged == nullptr);
                    if (staged) staged->applied = true;
                    heldFormat.release();
                    formatChangeHeld.store (false, std::memory_order_release);
                    // The engine fits again, so what was stopped comes back. The timer does this after its
                    // fences (endFormatAttempt): restarting the services can wait for another thread.
                    if (staged == nullptr && writesEnabled.load (std::memory_order_acquire))
                        startPreparedFormatServices();
                }
            }
            markAppPrepare();
            return;
        case kirin::PrepareAction::holdForRecord:
            heldFormat.hold (sampleRate, samplesPerBlock);
            formatChangeHeld.store (true, std::memory_order_release);
            markAppPrepare(); // Record keeps the engine's format; the APP's old audition ends
            requestServiceTimer(); // the held format is applied the moment Record lets go of the engine
            return;
        case kirin::PrepareAction::rebuild:
            break;
    }

    // A is mandatory before replacing the comparison-suspension owner, and stays until configureReferenceAudition()
    // gives the Reference this format. The timer has done this before its fence: it takes the Reference's own locks.
    KirinHypha* built = nullptr;
    if (staged == nullptr)
    {
        holdReferenceForFormatChange (true);
        selectReferenceA(); // and the APP's audition with it
        built = kirin::createEngineForRoles (sampleRate, roles); // before the old one goes
    }
    stopLiveCompareForFormatChange (staged == nullptr);
    if (staged == nullptr && built == nullptr && hyphaHandle != nullptr && kirin::measurable (sampleRate, roles))
    {
        // As after Record: the old engine stays, measures nothing and plays nothing, and the timer tries again.
        heldFormat.hold (sampleRate, samplesPerBlock);
        heldFormat.retryLater (juce::Time::getMillisecondCounterHiRes());
        formatChangeHeld.store (true, std::memory_order_release); // keeps the output at A from here
        holdReferenceForFormatChange (false);
        markAppPrepare();
        requestServiceTimer();
        return;
    }
    if (staged) staged->applied = true;

    lastProcessPositionValid = false;
    vst3EmptyFlushReported = false;
    lastProcessHadPosition = false;
    lastProcessNumFrames = 0;
    watchSilenceGate.reset();
    writesEnabled.store (false, std::memory_order_release);
    analysisApplication.engineDestroyed();
    KirinHyphaLocalBlindHold* candidateExclusion = nullptr; // an ended A/B still draining its return
    if (hyphaHandle != nullptr)
    {
        if (liveCompare.candidate.scope != 0)
            candidateExclusion = kirin_hypha_detach_local_blind (hyphaHandle, liveCompare.candidate.scope);
        if (! staged) kirin_hypha_destroy (replaceEngine (nullptr));
    }
    if (staged)
    {
        const juce::ScopedLock swap (engineSwapLock);
        staged->engines.replace (hyphaHandle); // detach only; no allocator or destructor
    }
    else
        replaceEngine (built);
    kirin_hypha_watch_vu_bind_realtime_clock (hyphaHandle, hyphaWatchVuClock);
    liveCompare.candidate.tailHold.attach (hyphaHandle);
    if (candidateExclusion != nullptr && ! kirin_hypha_attach_local_blind (hyphaHandle, candidateExclusion))
        liveCompare.candidate.scope = 0;
    // Every AAX host feeds SHARP through the engine-clock route: a certified build proves K within
    // its documented bound, any other build only through LISTEN's linear proof (AaxAnalysisClock.h).
    // LIVE and the absolute PSB keep the project timeline, so they never wait for either proof.
    if (hyphaHandle != nullptr)
        kirin_hypha_set_aax_analysis_ingress (hyphaHandle,
            wrapperType == juce::AudioProcessor::wrapperType_AAX, role == Role::Post);
    if (hyphaHandle != nullptr && wrapperType == juce::AudioProcessor::wrapperType_VST3
        && hypha::live_compare::certifiedVst3Analysis (liveClock.authority))
        kirin_hypha_set_content_analysis_ingress (hyphaHandle, role == Role::Post);
    if (hyphaHandle != nullptr && wrapperType == juce::AudioProcessor::wrapperType_AudioUnit)
        kirin_hypha_set_audio_unit_analysis_ingress (hyphaHandle, role == Role::Post);
    if (hyphaHandle != nullptr)
        kirin_hypha_set_chain_clock_policy (hyphaHandle,
                                           hypha::chain_clock_policy::current (wrapperType));
    if (hyphaHandle != nullptr) analysisApplication.engineCreated();
    if (staged)
    {
        const auto mode = hyphaHandle != nullptr ? kirin::productModeForRoles (roles) : kirin::PreparedProductMode::none;
        preparedFormat.channelRoles.swap (staged->displacedRoles);
        if (hyphaHandle != nullptr) preparedFormat.channelRoles.swap (staged->roles);
        preparedFormat.sampleRate = hyphaHandle != nullptr ? sampleRate : 0.0;
        preparedProductMode.store (static_cast<uint8_t> (mode), std::memory_order_release);
    }
    else
        preparedFormat = hyphaHandle != nullptr ? kirin::PreparedFormat { sampleRate, roles }
                                                : kirin::PreparedFormat {};
    markAppPrepare();
    if (! staged)
        preparedProductMode.store (static_cast<uint8_t> (
            hyphaHandle != nullptr ? kirin::productModeForRoles (roles)
                                   : kirin::PreparedProductMode::none),
            std::memory_order_release);
    heldFormat.release();
    formatChangeHeld.store (false, std::memory_order_release);

    // A fresh handle receives the current entitlement immediately. Further refreshes are tied to
    // editor open / pair-menu actions; there is no steady-state disk polling.
    // set_identity + enable_*_writes are deferred to the message-thread Timer
    // (enableWritesNow) so any setStateInformation restore is applied before enable.
    if (hyphaHandle != nullptr)
    {
        const uint8_t lic = staged != nullptr ? staged->license : kirin_hypha_load_license();
        cachedLicenseCode.store ((int) lic, std::memory_order_release);
        kirin_hypha_set_license (hyphaHandle, lic);
        // A recalled Studio Pro session may deliver setActive(false) before prepareToPlay creates
        // the Rust engine. Apply the retained host fact to every fresh handle so an insert that
        // was already OFF at project-open reaches the same ABS state as an explicit live click.
        hostComponentActivation.publish (hyphaHandle, true);
        // Logic stopped-state fix: re-prepare needs a fresh enable, but Logic may not call processBlock until
        // playback. Start a message-thread fallback so Inactive presence/candidates are published
        // even while stopped. If setStateInformation already arrived for this instance, skip the
        // grace delay; otherwise keep the window so project recall can restore identity before the
        // io_thread snapshots it.
        const int restoreDelay = stateInformationSeen.load (std::memory_order_acquire) ? 0 : kPrepareEnableDelayTicks;
        enableDelayTicks.store (restoreDelay, std::memory_order_release);
        enablePending.store (true, std::memory_order_release);
        requestServiceTimer();
    }
    // A null handle (create failure) is tolerated; processBlock / pollMeasureResult guard on it.
}

void KirinHyphaProcessorBase::applyHeldFormatIfRecordReleased()
{
    // B-334 keeps Stop authority with the user, so nothing here stops Record. It only re-applies
    // the format the host asked for once Record has released the engine on its own.
    {
        const juce::ScopedLock sl (handleLock);
        if (! heldFormat.held || hyphaHandle == nullptr
            || kirin_hypha_is_recording (hyphaHandle))
            return; // Never wait for the callback lock in steady Record.
        if (juce::Time::getMillisecondCounterHiRes() < heldFormat.retryAtMs) return;
    }
    // Neither engine/scratch preallocation nor destruction uses the callback fence.
    // Snapshot and publication retain the wrapper's native float/double exclusion.
    // Existing cross-subsystem invalidation still runs inside publication.
    HeldTimerPreparation plan;
    {
        const juce::ScopedTryLock fence (getCallbackLock());
        if (! fence.isLocked()) return;
        const juce::ScopedTryLock owner (handleLock);
        if (! owner.isLocked() || ! heldFormat.held || hyphaHandle == nullptr
            || kirin_hypha_is_recording (hyphaHandle)) return;
        plan.previous = hyphaHandle;
        plan.generation = liveCompare.formatGeneration.load (std::memory_order_acquire);
        plan.request = heldFormat;
        plan.layout = getChannelLayoutOfBus (true, 0);
        plan.channels = getTotalNumInputChannels();
        plan.useDouble = isUsingDoublePrecision();
    }
    plan.frames = hypha::preparedHostBlockFrames (plan.request.maxBlockFrames);
    plan.roles = kirin::channelRoles (plan.layout);
    plan.liveClock = hypha::live_compare_clock_policy::current (wrapperType, plan.request.sampleRate);
    plan.license = kirin_hypha_load_license();
    {
        const juce::ScopedLock owner (handleLock);
        if (! heldFormat.held || hyphaHandle != plan.previous
            || liveCompare.formatGeneration.load (std::memory_order_acquire) != plan.generation
            || kirin_hypha_is_recording (hyphaHandle)) return;
        plan.rebuild = ! preparedFormat.matches (plan.request.sampleRate, plan.roles);
    }
    hypha::prepareIngressScratch (plan.interleaved, (size_t) plan.frames * (size_t) juce::jmax (1, plan.channels));
    if (plan.useDouble && plan.channels >= 1 && plan.channels <= 2)
        plan.precision.assign ((size_t) plan.frames * (size_t) plan.channels, 0.0f);
    if (plan.rebuild)
        plan.engines.next = kirin::createEngineForRoles (plan.request.sampleRate, plan.roles);
    if (plan.rebuild && plan.engines.next == nullptr && kirin::measurable (plan.request.sampleRate, plan.roles))
    {
        // Nothing was applied: the format stays held, which keeps the output at A, and the next attempt may succeed.
        const juce::ScopedLock owner (handleLock);
        if (liveCompare.formatGeneration.load (std::memory_order_acquire) == plan.generation)
            heldFormat.retryLater (juce::Time::getMillisecondCounterHiRes());
        return;
    }
    // Everything that can wait for another thread comes before the callback fence: the capture's worker may want
    // handleLock, and ending an audition takes the Reference's locks, under which its worker may be reading a file.
    struct AttemptEnd
    {
        KirinHyphaProcessorBase& processor;
        const HeldTimerPreparation& plan;
        bool started = false;
        ~AttemptEnd() { if (started) processor.endFormatAttempt (plan.applied && ! plan.rebuild); }
    } attemptEnd { *this, plan };
    {
        const juce::ScopedTryLock services (formatServicesLock);
        if (! services.isLocked()) return; // a native prepare is under way: come back next tick
        {
            // That took its time. A native prepare in between has settled the format: nothing of the user's is ended
            // for this plan, and none can start before the audition is ended below.
            const juce::ScopedLock owner (handleLock);
            if (! heldFormat.held || hyphaHandle != plan.previous
                || liveCompare.formatGeneration.load (std::memory_order_acquire) != plan.generation) return;
        }
        // Record began again: its capture stays, nothing of the user's is ended, and a later tick asks again.
        if (stopLocalBlindCaptureForFormatChange (plan.request.sampleRate, plan.roles)) return;
        attemptEnd.started = true;
        holdReferenceForFormatChange (true);
        selectReferenceA(); // and the APP's audition with it
        const juce::ScopedLock owner (handleLock);
        if (hyphaHandle != nullptr) kirin_hypha_watch_retire_format_observations (hyphaHandle);
    }
    {
        // Wait on the message thread for a current callback to finish rather than repeatedly
        // create a new engine and throw it away on a busy block. Never wait on handleLock here.
        // Both engine locks stay held to the end of the publication, so nothing in it waits for them again.
        const juce::ScopedLock fence (getCallbackLock());
        const juce::ScopedTryLock owner (handleLock);
        const juce::ScopedTryLock swap (engineSwapLock); // an audition's file lock may be inside: come back next tick
        const juce::ScopedTryLock services (formatServicesLock); // never waited for under the callback fence
        const auto* bus = getBus (true, 0);
        if (! owner.isLocked() || ! swap.isLocked() || ! heldFormat.held || ! services.isLocked()
            || hyphaHandle != plan.previous
            || liveCompare.formatGeneration.load (std::memory_order_acquire) != plan.generation
            || heldFormat.sampleRate != plan.request.sampleRate
            || heldFormat.maxBlockFrames != plan.request.maxBlockFrames
            || (bus ? bus->getCurrentLayout() != plan.layout : ! plan.layout.isDisabled())
            || getTotalNumInputChannels() != plan.channels || isUsingDoublePrecision() != plan.useDouble
            || plan.rebuild != (! preparedFormat.matches (plan.request.sampleRate, plan.roles))
            || kirin_hypha_is_recording (hyphaHandle)) return;
        prepareEngineForHost (plan.request.sampleRate, plan.request.maxBlockFrames, &plan);
    }
    if (plan.applied)
        liveCompare.ring.collect(); // a single reader check outside the callback and engine locks
    // The plan's destructor retires the old engine (and discarded staging) only here, after
    // both scopes. Only the existing message-thread enable step can activate the new writer.
}
