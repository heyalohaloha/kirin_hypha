#include "PluginProcessor.h"
#include "app_compare/AppNativeClock.h"
using hypha::app_compare::appCallbackNanos;
#include "chain_trace/ChainTraceScope.h"
#if defined (__APPLE__) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
 #include <time.h>
#endif

#if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
// Capture timestamps and the receiver must share the same clock after sleep.
std::uint64_t hypha::app_compare::appCallbackNanos() noexcept
{
   #if defined (__APPLE__) && ! defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    return ::clock_gettime_nsec_np (CLOCK_UPTIME_RAW);
   #else
    return hypha::live_compare::callbackWallNanos();
   #endif
}
#endif

// Explicit comparison paths stay after the canonical input measurement transaction.
void KirinHyphaProcessorBase::processComparisonPaths (
    juce::AudioBuffer<float>& buffer, const hypha::HostProcessClock& clock,
    bool timelineActive, bool bypassed, bool nonRealtimeMode, bool parameterFlush)
{
    hypha::chain_trace::Scope trace (liveCompare, buffer.getArrayOfReadPointers(),
        buffer.getNumChannels(), buffer.getNumSamples(), preparedFormat.sampleRate,
        role == Role::Post, static_cast<int> (wrapperType), clock, bypassed, nonRealtimeMode, isUsingDoublePrecision() ? 64 : 32);
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    const auto appReturning = role == Role::Post
        ? postAppReturnRequested.load (std::memory_order_acquire) : 0;
    const auto localDawRequest = role == Role::Post ? postAppLocalDawWitness.request() : 0;
    std::uint64_t writtenAudibleApp = 0;
   #endif
    if (formatChangeHeld.load (std::memory_order_acquire))
    {
        // Native channels/rate may already differ from the retained Record engine.
        // No compare producer or consumer may copy, attenuate, substitute or attest this buffer.
        liveCompare.w5Watch.finish();
        processLiveCompare (buffer, clock, bypassed, nonRealtimeMode, false);
       #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
        noteHostBlockWithoutPostAppOutput();
       #endif
        return;
    }
    // A dormant lane is one atomic null-pointer check. Once a non-RT owner arms it, the exact
    // role-local A input is copied before any audition path can replace the output buffer.
    const hypha::local_blind::CaptureClockObservation captureClock {
        clock.positionSamples, buffer.getNumSamples(), clock.clockSource,
        clock.presentationSource, clock.inputPresentationSamples,
        clock.outputPresentationSamples, clock.hasPosition, timelineActive, bypassed,
        ! nonRealtimeMode, clock.inputPresentationValid, clock.outputPresentationValid
    };
   #if JUCE_DEBUG
    constexpr bool diagnosticCaptureEnabled = true;
   #else
    const bool diagnosticCaptureEnabled = localBlindProductSupported();
   #endif
    if (diagnosticCaptureEnabled)
        localBlindCapture.process (buffer.getArrayOfReadPointers(), getTotalNumInputChannels(),
                                   captureClock, static_cast<std::uint32_t> (preparedFormat.sampleRate));

    // The admitted session owns exact, immutable PCM and its epochs. Runtime clock/PDC
    // continuity remains required; a trial never creates another Analysis slot.
    if (localBlindProductSupported()
        && role == Role::Post && localBlindProductSession.hasPublishedRealtime())
    {
        liveCompare.w5Watch.finish();
        hypha::local_blind::TrialBlock block;
        block.sampleRate = static_cast<std::uint32_t> (preparedFormat.sampleRate);
        block.position = clock.positionSamples;
        block.positionValid = clock.hasPosition;
        block.playing = clock.playing;
        block.realtime = ! nonRealtimeMode;
        block.bypassed = bypassed;
        block.clock = { clock.clockSource, clock.presentationSource,
                        clock.inputPresentationSamples, clock.outputPresentationSamples,
                        clock.inputPresentationValid, clock.outputPresentationValid };
        // The host looping boolean authorizes only the exact native end->start wrap that the
        // renderer itself observes. PPQ loop points are never converted into sample boundaries.
        block.exactLoopRangeValid = clock.loop.active;
        if (localBlindProductSession.render (buffer.getArrayOfWritePointers(), buffer.getNumChannels(),
                                             buffer.getNumSamples(), block))
        {
            if (! parameterFlush) processLiveCompare (buffer, clock, bypassed, nonRealtimeMode, true);
           #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
            noteHostBlockWithoutPostAppOutput();
           #endif
            return;
        }
    }
#if ! KIRIN_HYPHA_PRE_DISPLAY
    // 仕様 A：オフライン書き出しを見たら、メッセージスレッドが停止前の選択の保留を消す（ここでは知らせるだけ）。
    if (role == Role::Post && referenceAuditionController != nullptr && nonRealtimeMode)
        referenceAuditionController->noteOfflineRender();
    if (role == Role::Post && referenceAuditionController != nullptr)
        referenceAuditionController->observeTransport (clock.positionSamples, clock.hasPosition, clock.playing);
    if (role == Role::Post && referenceAuditionController != nullptr)
        referenceAuditionController->observeAInput (
            buffer, clock.positionSamples, clock.hasPosition, clock.playing,
            ! bypassed && ! nonRealtimeMode && licenseIsOs(), clock.clockSource, !bypassed && !nonRealtimeMode,
            {clock.inputPresentationSamples,clock.outputPresentationSamples,clock.presentationSource,clock.inputPresentationValid,clock.outputPresentationValid});
    if (role == Role::Post && referenceAuditionController != nullptr && liveCompare.trace)
        if (auto* row = liveCompare.trace->row())
            row->referenceV = referenceAuditionController->versionTraceRow();
    // Explicit B is an output-only audition copy. A has already been measured. Offline
    // render, bypass, missing project time, cache miss, and every consumer failure keep A intact.
    bool referenceRendered = false;
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL)
    bool referenceAttenuated = false;
    if (role == Role::Post)
        appRefOutput.noteDAW (buffer.getArrayOfReadPointers(), buffer.getNumChannels(),
                              buffer.getNumSamples(), ! bypassed && ! nonRealtimeMode);
   #endif
    if (role == Role::Post && referenceAuditionController != nullptr)
        referenceRendered = referenceAuditionController->renderSelectedB (
            buffer, clock.positionSamples, clock.hasPosition,
            ! bypassed && ! nonRealtimeMode && licenseIsOs(),
            ! bypassed && ! nonRealtimeMode, liveCompare.w5Watch.beforeOutput()
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL)
            , &referenceAttenuated
   #endif
        );
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL)
    // The pre-output A observer and existing REF destinations have already run.
    // Existing ownership is not stolen by an asynchronous helper packet.
    if (role == Role::Post && (appRefOutput.armed() || appRefOutput.switching()))
    {
        const auto states = appOutputStatesRealtime();
        const hypha::app_compare::RefOutput::Callback facts {
            clock.playing && hostTransportReport() == HostTransportReport::playing,
            nonRealtimeMode, bypassed, isHostRecording(),
            referenceRendered || referenceAttenuated || liveCompare.trace != nullptr
                || formatChangeHeld.load (std::memory_order_acquire), states,
            meterContextPreference() == hypha::meter_context::MeterContext::twoMix, preparedFormat.generation };
        if (appRefOutput.render (buffer.getArrayOfWritePointers(), buffer.getNumChannels(),
                                buffer.getNumSamples(), preparedFormat.sampleRate,
                                &appCallbackNanos, facts, liveCompare.w5Watch.beforeOutput()
       #if defined (__APPLE__) || defined (_WIN32)
                                // Only a double block is written again, and proved, after this float view.
                                , &writtenAudibleApp, isUsingDoublePrecision() ? &appNativeWrite : nullptr
       #endif
                                ))
            referenceRendered = true;
    }
   #endif
    // Local capture, Reference and APP still see the callback. Do not feed
    // a zero-length block into the live ring or acknowledge a return to A.
    if (parameterFlush) return;
    // Live PRE/POST compare comes last: A is already observed and another audition keeps POST.
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
    bool ordinaryPostUnchanged = false;
    processLiveCompare (buffer, clock, bypassed, nonRealtimeMode, referenceRendered,
                        appReturning != 0 || localDawRequest != 0 ? &ordinaryPostUnchanged : nullptr);
    if (writtenAudibleApp != 0) postAppNativeAudition.stage (writtenAudibleApp, preparedFormat.generation);
    if (appReturning != 0 || localDawRequest != 0)
    {
        const auto callback = hostProcessHeartbeatValue();
        const bool ordinaryA = ordinaryPostUnchanged && ! referenceAttenuated && writtenAudibleApp == 0
            && ! isHostRecording() && ! formatChangeHeld.load (std::memory_order_acquire);
        if (localDawRequest != 0)
            postAppLocalDawWitness.publish (localDawRequest, callback, ordinaryA && ! appRefOutput.wantsApp(),
                                            preparedFormat.generation, preparedFormat.callbackBoundary);
        if (appReturning != 0 && postAppReturnRequested.load (std::memory_order_acquire) == appReturning)
        {
            if (ordinaryA && ! appRefOutput.armed())
                postAppOutputWitness.confirm (appReturning, callback, std::max (preparedFormat.callbackBoundary,
                    postAppReturnAfterCallback.load (std::memory_order_relaxed)));
        }
    }
   #else
    processLiveCompare (buffer, clock, bypassed, nonRealtimeMode, referenceRendered);
   #endif
#else
    if (parameterFlush) return;
    // The PRE product feeds the live compare ring only while a POST session demands it.
    processLiveCompare (buffer, clock, bypassed, nonRealtimeMode, false);
#endif
}

#if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
void KirinHyphaProcessorBase::noteHostBlockWithoutPostAppOutput (bool silent) noexcept
{
    if (role != Role::Post)
        return;
    postAppNativeAudition.clear();
    appRefOutput.noteHostBlockWithoutApp (silent);
    if (appRefOutput.armed()) appRefOutput.discardQueuedAudio (appCallbackNanos());
    // A skipped block neither proves nor undoes a completed return.
}
#endif

// What the last block actually played, for LISTEN's notice. A plain atomic read; once the host stops
// calling the audio callback, nothing plays and no role is named.
int KirinHyphaProcessorBase::referenceOutputSlot() const noexcept
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    return referenceAuditionController != nullptr && heartbeatLive() ? referenceAuditionController->outputSlot() : 0;
#else
    return 0;
#endif
}

hypha::output_owner::States KirinHyphaProcessorBase::referenceOwnOutputStates() const
{
#if ! KIRIN_HYPHA_PRE_DISPLAY
    return referenceAuditionController != nullptr ? referenceAuditionController->ownOutputStates() : 0;
#else
    return 0;
#endif
}
