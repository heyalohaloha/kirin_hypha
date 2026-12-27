#include "ProcessorRecordWindow.h"
template <typename Sample>
bool KirinHyphaProcessorBase::processSignalNative (juce::AudioBuffer<Sample>& buffer,
    const hypha::HostProcessClock& processClock) noexcept
{
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.noteHostFlags ((isHostRecording() ? hypha::u07q::Run::observedRecord : 0u)
        | (isNonRealtime() ? hypha::u07q::Run::observedOffline : 0u)
        | (bypassParam != nullptr && bypassParam->get() ? hypha::u07q::Run::observedBypass : 0u));
   #endif
    if (isNonRealtime())
    {
        // Do not consume the normal offline Record callback or prove release.
        signalMeasureCallback.invalidateForNativeRelease (SignalEnd::offlineRender);
       #if defined (KIRIN_HYPHA_U07Q)
        signalMeasureCallback.withoutUsableNativePath (buffer, role == Role::Post, true);
       #endif
        return false;
    }
    const auto hostTransport = hostTransportReport();
    const auto reported = hypha::clock_source_contract::provenTransport (
        static_cast<std::uint8_t> (hostTransport == HostTransportReport::stopped ? 1
            : hostTransport == HostTransportReport::playing ? 2 : 0), processClock.stopUnproven);
    // REAPER's own play state, asked in this block: the witness while the VST3 context is
    // unreported or its stop is unproven (read-ahead), and playback or recording REAPER
    // runs even when the context still says stopped.
    const auto transport = hypha::live_compare::signalTransport (reported, processClock.playing, isHostRecording(),
        nativeHostContext.reaper.transport (reported == 0 || signalMeasureCallback.hasPrepared()));
    const auto wrapper = static_cast<std::uint8_t> (wrapperType == wrapperType_AudioUnit ? 1
        : wrapperType == wrapperType_VST3 ? 2 : wrapperType == wrapperType_AAX ? 3 : 0);
    const auto exactRate = hypha::signal_measure::exactOutputRate (preparedFormat.sampleRate);
    // PRE's existing wall-time field may be zero; never recycle a prior block's time.
    const auto signalNanos = processClock.callbackNanos != 0 ? processClock.callbackNanos
        : hypha::live_compare::callbackWallNanos();
    const auto prepareEpoch = liveCompare.formatGeneration.load (std::memory_order_acquire);
    const auto channels = getTotalNumInputChannels();
    if (formatChangeHeld.load (std::memory_order_acquire))
    {
        // Record keeps the old format; the output runs at the host's new rate already.
        const auto heldRate = hypha::signal_measure::exactOutputRate (getSampleRate());
       #if defined (KIRIN_HYPHA_U07Q)
        return signalMeasureCallback.withoutUsableNativePath (buffer, role == Role::Post, false, heldRate);
       #else
        return signalMeasureCallback.withoutUsableNativePath (buffer, role == Role::Post,
            SignalEnd::formatChange, heldRate, transport, signalNanos);
       #endif
    }
    const auto foreignOutputStates = outputStatesRealtime (false)
        & ~hypha::output_owner::bit (hypha::output_owner::State::signalMeasure);
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.reported.store (transport != 0);
    qualification.recording.store (isHostRecording());
    const auto frames = buffer.getNumSamples();
    const hypha::u07q::Format actual { prepareEpoch, exactRate,
        static_cast<std::uint32_t> (frames > 0 ? frames : 0), wrapper,
        static_cast<std::uint8_t> (channels), static_cast<std::uint8_t> (sizeof (Sample) * 8) };
    const unsigned fault = isHostRecording() ? 11u : isNonRealtime() ? 12u
        : (bypassParam && bypassParam->get()) ? 13u : transport != 1 ? 14u : foreignOutputStates ? 15u
        : ! processClock.hasPosition || processClock.clockSource != KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE ? 16u : 0u;
    const bool isolated = qualification.observe (buffer, processClock, actual, signalNanos, fault, role == Role::Post);
    if (qualification.failed() && (role == Role::Pre || ! signalMeasureCallback.ownsPostOutput()))
        signalMeasureCallback.invalidateForNativeRelease (SignalEnd::qualificationFailed);
    if (! isolated && ! signalMeasureCallback.hasPrepared() && ! signalMeasureCallback.hasReturnFadeOnAudioThread()) return false;
   #else
    hypha::signal_product::LastPre tail {};
   #endif
    const auto signal = signalMeasureCallback.process (buffer, processClock, signalNanos, prepareEpoch, exactRate,
        wrapper, role == Role::Post, channels, transport,
        isNonRealtime(), bypassParam != nullptr && bypassParam->get(), foreignOutputStates != 0
       #if ! defined (KIRIN_HYPHA_U07Q)
        , isHostRecording(), &tail
       #endif
        );
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.recordOutput (signal, signalNanos, hypha::u07q::nativeClock (processClock, actual)
        ? static_cast<std::uint64_t> (processClock.auxiliary.samples) + actual.frames : 0);
    if (! isolated && ! signal.isolated) return false;
   #else
    if (! signal.isolated) return false;
   #endif
    // Explicit SIGNAL does not feed normal capture, Reference or Watch.
    kirin_hypha_set_signal_state (hyphaHandle, KIRIN_SIGNAL_STATE_INACTIVE);
    feedNoMeasurement (static_cast<std::uint32_t> (channels > 0 ? channels : 0));
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (role == Role::Pre) signalMeasureCallback.finishPre (tail);
   #endif
    return true;
}

template bool KirinHyphaProcessorBase::processSignalNative<double> (
    juce::AudioBuffer<double>&, const hypha::HostProcessClock&) noexcept;
template <typename Sample>
bool KirinHyphaProcessorBase::processSignalReleaseOnly (juce::AudioBuffer<Sample>& buffer,
                                                       SignalEnd cause, bool offline) noexcept
{
    if (offline)
    {
        signalMeasureCallback.invalidateForNativeRelease (SignalEnd::offlineRender);
        return false;
    }
    // An idle PRE cannot own a POST mute or return fade. Keep the existing
    // invalidation/retirement call, but skip the otherwise unused host clock.
    if (role == Role::Pre && ! signalMeasureCallback.hasPrepared())
    {
       #if defined (KIRIN_HYPHA_U07Q)
        return signalMeasureCallback.withoutUsableNativePath (buffer, false, false);
       #else
        return signalMeasureCallback.withoutUsableNativePath (buffer, false, cause);
       #endif
    }
    // Read only the current transport, never the ordinary callback's clock
    // publisher: direct bypass has already retired the meters and ingress.
    bool playing = false, recording = false, reported = false;
    bool nativeVst3 = false;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            playing = pos->getIsPlaying();
            recording = pos->getIsRecording();
            reported = true;
           #if KIRIN_HYPHA_AU_CLOCK_PROVENANCE
            if (wrapperType == juce::AudioProcessor::wrapperType_AudioUnit)
                reported = pos->getKirinPlayingReported();
           #endif
           #if KIRIN_HYPHA_PRESENTATION_CLOCK
            if (wrapperType == juce::AudioProcessor::wrapperType_VST3)
                nativeVst3 = pos->getKirinVst3TransportContextPresent();
            if (wrapperType == juce::AudioProcessor::wrapperType_AAX && ! playing)
                reported = pos->getKirinAaxStoppedSelectionReported();
           #endif
        }
    reported = hypha::clock_source_contract::useReportedTransport (reported,
        wrapperType == juce::AudioProcessor::wrapperType_VST3, nativeVst3);
    // Only an affirmative current playback report can count toward release.
    const auto transport = hypha::live_compare::signalTransport (
        static_cast<std::uint8_t> (reported && playing ? 2 : 0), playing, recording,
        nativeHostContext.reaper.transport (false));
    const auto exactRate = hypha::signal_measure::exactOutputRate (
        formatChangeHeld.load (std::memory_order_acquire) ? getSampleRate() : preparedFormat.sampleRate);
   #if defined (KIRIN_HYPHA_U07Q)
    juce::ignoreUnused (cause);
    return signalMeasureCallback.withoutUsableNativePath (buffer, role == Role::Post, false, exactRate);
   #else
    return signalMeasureCallback.withoutUsableNativePath (buffer, role == Role::Post, cause, exactRate, transport,
        hypha::live_compare::callbackWallNanos());
   #endif
}
template bool KirinHyphaProcessorBase::processSignalReleaseOnly<double> (
    juce::AudioBuffer<double>&, SignalEnd, bool) noexcept;


// A real-time VST3 parameter flush is not a transport/audio observation. Leave
// bypass, offline, malformed I/O and the existing qualification callback alone.
bool KirinHyphaProcessorBase::handleEmptyVst3ParameterFlush (int frames, int channels,
                                                            int actual, int outputs) noexcept
{
   #if defined (KIRIN_HYPHA_U07Q)
    juce::ignoreUnused (frames, channels, actual, outputs);
    return false;
   #else
    if (wrapperType != wrapperType_VST3) return false;
    if (frames != 0) { vst3EmptyFlushReported = false; return false; }
    if (vst3ParameterBypassed() || isNonRealtime() || hyphaHandle == nullptr
        || channels < 1 || channels > actual || outputs > actual)
        return false;
    // Report one genuine empty callback; repeated flushes cannot extend old
    // playback, VU, comparison, retry, or recording state.
    if (! vst3EmptyFlushReported)
    {
        vst3EmptyFlushReported = true;
        kirin_hypha_push_samples (hyphaHandle, nullptr, 0, static_cast<std::uint32_t> (channels));
    }
    return true;
   #endif
}

// Included once by PluginProcessor.cpp: the common float input transaction.
void KirinHyphaProcessorBase::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto watchStart = signalFromNativeDouble && signalDoubleClock
        ? signalDoubleClock->watchIngressNanos : hypha::live_compare::callbackWallNanos();
    juce::ScopedNoDenormals noDenormals;

   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    const hypha::app_compare::PostAppNativeAuditionWitness::Block appOutput (
        role == Role::Post && ! signalFromNativeDouble ? &postAppNativeAudition : nullptr, hostProcessHeartbeat);
   #endif
    const int numCh     = getTotalNumInputChannels();
    const int numOut    = getTotalNumOutputChannels();
    const int actual    = buffer.getNumChannels();
    const int numFrames = buffer.getNumSamples();
    if (handleEmptyVst3ParameterFlush (numFrames, numCh, actual, numOut)) return;

    // R-12 A path: read-only passthrough. Explicit POST Reference B, if selected, is rendered
    // only after the canonical A measurement transaction at the end of this callback.
    for (int ch = numCh; ch < juce::jmin (numOut, actual); ++ch)
        buffer.clear (ch, 0, numFrames);

    const bool nonRealtimeMode = isNonRealtime();

    // Not locked on the audio thread: JUCE suspends processing around prepare/release,
    // so hyphaHandle is stable here. (The editor poll and create/destroy use handleLock.)
    if (hyphaHandle == nullptr || actual < juce::jmax (numCh, numOut))
    {
        if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
        noteHostBlockWithoutPostAppOutput();
   #endif
        processSignalReleaseOnly (buffer, SignalEnd::noAudioPath, nonRealtimeMode);
        return;
    }

    // Enable writes once, deferred to the message-thread Timer so any
    // setStateInformation (identity / pair name restore) can win before the io_thread snapshots
    // path identity. The audio thread does ONLY lock-free atomics (no alloc/lock/syscall).
    if (! writesEnabled.load (std::memory_order_acquire))
    {
        if (stateInformationSeen.load (std::memory_order_acquire))
            enableDelayTicks.store (0, std::memory_order_release);
        enablePending.store (true, std::memory_order_release);
    }
    // --- Signal state derivation (parity: hypha_pre.rs:397-403) -------------------
    const bool bypassed = (bypassParam != nullptr && bypassParam->get());
    auto processClock = signalFromNativeDouble && signalDoubleClock
        ? *signalDoubleClock : readHostProcessClock (buffer.getNumSamples());
    processClock.watchIngressNanos = watchStart;
    const auto [playing, hasPosition, clockSource, positionSamples, hasClockEnd, clockStartSamples, clockEndSamples,
          presentationSource, inputPresentationValid, inputPresentationSamples, outputPresentationValid,
          outputPresentationSamples, looping, auxiliaryClock, callbackNanos, vst3BlockTiming, watchIngressNanos, stopUnproven] = processClock;
    juce::ignoreUnused (looping, callbackNanos, vst3BlockTiming, stopUnproven);
    lastPlaying.store (playing, std::memory_order_release); // POST pair lock reads this
    const bool measurementIsolated = role == Role::Post && candidateMeasurementIsolated();
    if (! signalFromNativeDouble && processSignalNative (buffer, processClock))
    {
        if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
        return;
    }
    if (measurementIsolated)
    {
        // A/B changes the upstream B input. No normal history, Record, capture or
        // Reference observer may consume it, including fallback and the downstream return.
        kirin_hypha_set_signal_state (hyphaHandle, KIRIN_SIGNAL_STATE_INACTIVE);
        liveCompare.w5Watch.invalidThrough.store (hostProcessHeartbeatValue(), std::memory_order_release);
        liveCompare.w5Watch.linearCurrentGeneration.store (0, std::memory_order_release);
        feedNoMeasurement (static_cast<std::uint32_t> (numCh));
        hypha::chain_trace::Scope trace (liveCompare, buffer.getArrayOfReadPointers(), numCh,
            numFrames, preparedFormat.sampleRate, true, static_cast<int> (wrapperType), processClock,
            bypassed, isNonRealtime(), isUsingDoublePrecision() ? 64 : 32);
        processLiveCompare (buffer, processClock, bypassed, isNonRealtime(), false);
        pushPairedAnalysis (0, static_cast<std::uint32_t> (numCh), 0);
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
        noteHostBlockWithoutPostAppOutput();
   #endif
        return;
    }
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    preDisplayClock.publish (positionSamples, preparedFormat.sampleRate,
                             static_cast<std::uint32_t> (juce::jmax (0, numFrames)), playing,
                             static_cast<hypha::pre_display::ClockSource> (clockSource));
#endif
    const bool positionChanged = hasPosition && lastProcessPositionValid
                              && positionSamples != lastProcessPositionSamples;
    const bool watchSampleTimelineStartedNewPass =
        hypha::signal_state_contract::WatchSilenceGate::sampleTimelineStartsNewPass (
            hasPosition,
            lastProcessPositionValid && lastProcessHadPosition,
            positionSamples,
            lastProcessPositionSamples,
            lastProcessNumFrames);
    if (hasPosition)
    {
        lastProcessPositionValid = true;
        lastProcessPositionSamples = positionSamples;
        lastProcessNumFrames = (uint64_t) juce::jmax (0, numFrames);
    }
    lastProcessHadPosition = hasPosition;
    const bool silent = bufferIsSilent (buffer);
    const bool recording = kirin_hypha_is_recording (hyphaHandle);
    if (! recording)
    {
        recordStartWindowLatched = false;
        recordNativeRangeLatched = false;
    }
    // Some AU hosts omit the optional transport callback. A valid AudioUnit render timestamp is
    // still an exact processing timeline, so non-silent Watch audio and an already-started Record
    // can advance on it. Clock availability alone is not transport authority: otherwise silent
    // idle callbacks between Record and Drop would be captured as Record pre-roll.
    const bool measurementTimelineActive = playing
                                        || clockSource == KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE;
    lastMeasurementTimelineActive.store (measurementTimelineActive, std::memory_order_release);
    const uint8_t previousSignalState = kirin_hypha_get_signal_state (hyphaHandle);
    const bool watchAvailabilityBoundary = ! recording
                                        && ! bypassed
                                        && measurementTimelineActive
                                        && previousSignalState != KIRIN_SIGNAL_STATE_ACTIVE;
    // A single silent callback used to collapse PRE to Inactive, clear its measurement engine,
    // blank the live analysis views, and drop the paired POST delta for one or more UI ticks. Keep
    // Watch and the displayed live input through musical rests shorter than the exact 3 s LUFS-S
    // window. Transport stop, bypass, and every Record/TRACE path keep their existing state rules.
    const bool watchActiveThroughSilence = watchSilenceGate.observeBlock (
        hypha::signal_state_contract::WatchSilenceGate::eligible (
            bypassed, recording, measurementTimelineActive),
        watchSampleTimelineStartedNewPass || watchAvailabilityBoundary,
        silent,
        (uint64_t) juce::jmax (0, numFrames),
        preparedFormat.sampleRate);
    const bool stateSilent = silent && ! watchActiveThroughSilence;
    liveInputPresent.store (! stateSilent, std::memory_order_relaxed); // same rests as Watch
    const auto window = hypha::recordWindow (positionSamples, numFrames, recording, hasPosition,
                                             hasClockEnd, clockStartSamples, clockEndSamples);
    const auto windowStartFrame = window.start;
    const auto windowEndFrame = window.end;
    const auto windowPositionSamples = window.position;
    const auto windowNumFrames = window.frames;

    // C ABI signal-state codes: 0 = Inactive, 1 = Active, 2 = Bypassed.
    const uint8_t stateCode = resolveSignalStateCode (bypassed, measurementTimelineActive,
                                                      stateSilent, recording, nonRealtimeMode);
    kirin_hypha_set_signal_state (hyphaHandle, stateCode);
    const bool watchAvailabilityStartedNewPass =
        hypha::signal_state_contract::availabilityStartsNewPass (
            previousSignalState, stateCode, recording);
    kirin_hypha_note_transport_block (hyphaHandle, measurementTimelineActive, hasPosition,
                                      positionSamples, (uint64_t) numFrames,
                                      watchAvailabilityStartedNewPass);
    // editor は signalStateLive()（FFI 直読 / heartbeat-aware）で表示分岐する。

    // --- Feed the engine ---------------------------------------------------------
    // Watch meters push when Active. Record only enters after a real rendered/replayed
    // window has established the native sample start; later silent position-advanced
    // windows may continue the already-started Record timeline.
    const bool captureBuffer = shouldCaptureBufferForMeasurement (stateCode,
                                                                  bypassed,
                                                                  recording,
                                                                  measurementTimelineActive,
                                                                  positionChanged,
                                                                  nonRealtimeMode);
    const bool recordStartCandidateWindow = captureBuffer
                                         && recording
                                         && hasPosition
                                         && windowNumFrames > 0
                                         && numCh > 0
                                         && (stateCode == 1 || playing || nonRealtimeMode || hasClockEnd);
    const bool renderedRecordWindow = recording
                                   && hasPosition
                                   && windowNumFrames > 0
                                   && numCh > 0
                                   && captureBuffer
                                   && (recordStartWindowLatched || recordStartCandidateWindow);
    // An explicit native WAV range is a producer TakeStart edge. Offline entry is intentionally
    // not derived from Record state here: the FFI observes the first fully-admitted offline Watch
    // callback, before Record acknowledgement, and preserves its raw pre-roll for WAV sample 0. Forcing the first
    // Record callback would discard that exact prefix and recreate the 7,676-sample skew class.
    const bool forceTakeStartEpoch = renderedRecordWindow
                                  && hasClockEnd
                                  && ! recordNativeRangeLatched;
    // While a format change is held, the engine is still built for the old one. Audio keeps
    // passing through untouched (R-12), but it is not fed to a meter that would measure it as
    // something it is not. The keepalive below still advances the heartbeat.
    const bool formatHeld = formatChangeHeld.load (std::memory_order_acquire);
    const bool pushBuffer = ! formatHeld && (recording ? renderedRecordWindow : captureBuffer);
    kirin_hypha_note_record_window (hyphaHandle,
                                    recording,
                                    renderedRecordWindow,
                                    playing,
                                    nonRealtimeMode,
                                    hasPosition,
                                    windowPositionSamples,
                                    windowNumFrames,
                                    clockStartSamples,
                                    hasClockEnd,
                                    clockEndSamples);
    // push_samples advances heartbeat internally, so a 0-frame call is a heartbeat-only
    // keepalive for the non-captured Inactive / Bypassed case.
    uint64_t optionalInputFrames = 0;
    struct Compare {
        KirinHyphaProcessorBase& processor;
        juce::AudioBuffer<float>& audio;
        const hypha::HostProcessClock& clock;
        bool active, bypass, offline;
        static void run (void* p) {
            auto& c = *static_cast<Compare*>(p);
            c.processor.processComparisonPaths (c.audio, c.clock, c.active, c.bypass, c.offline);
        }
    } compare { *this, buffer, processClock, measurementTimelineActive, bypassed, nonRealtimeMode };
    hypha::live_compare::W5Work work { liveCompare.w5Watch, { &compare, Compare::run },
        static_cast<unsigned> (windowStartFrame), static_cast<unsigned> (windowNumFrames) };
    // VST3 may call with enabled buses and zero frames. W5 reserves PCM, never an
    // empty heartbeat. Keep the ordinary transaction for this callback, even
    // when Watch is still Active through a short rest.
    const bool watch = pushBuffer && windowNumFrames != 0
        && !recording && playing && !bypassed && !nonRealtimeMode
        && stateCode == KIRIN_SIGNAL_STATE_ACTIVE && numCh >= 1 && numCh <= 2 && w5OrdinaryWatch();
    if (pushBuffer)
    {
        const bool blockAccepted = feedMeasurementInput (buffer, processClock, windowStartFrame,
            windowEndFrame, windowPositionSamples, windowNumFrames, forceTakeStartEpoch, watch ? &work : nullptr);
        if (blockAccepted)
        {
            optionalInputFrames = windowNumFrames;
            // Producer take boundaries are commit facts, not callback intentions. If the
            // complete audio+clock transaction is rejected, the next eligible callback must
            // still carry the same first-Record/native-range edge.
            if (renderedRecordWindow)
            {
                recordStartWindowLatched = true;
                if (hasClockEnd)
                    recordNativeRangeLatched = true;
            }
        }
    }
    else if (! formatHeld && ! nonRealtimeMode && numFrames > 0 && numCh >= 1 && numCh <= 2
             && stateCode == KIRIN_SIGNAL_STATE_INACTIVE
             && lastHostTransport.load (std::memory_order_acquire) == HostTransportReport::stopped)
    {
        feedNoMeasurement (static_cast<uint32_t> (numCh), watchIngressNanos);
    }
    else
    {
        feedNoMeasurement ((uint32_t) numCh);
    }

    const bool projectWatch = liveCompare.clockAuthority == static_cast<std::uint8_t> (hypha::live_compare::ClockAuthority::certifiedProject);
    // Ordinary ingress above already supplied the heartbeat. A matching
    // parameter flush must not revoke W5, restart PRE or report a lost FFT block.
    if (projectWatch && liveCompare.watchFlush.observe (processClock, numFrames, numCh,
            pushBuffer && ! recording && ! bypassed && ! nonRealtimeMode && ! isHostRecording()
                && ! liveCompare.candidate.receiver.hasPublishedRealtime() && ! liveCompare.candidate.tail.load()
                && ! liveCompare.authority.restoring() && ! localBlindProductSession.hasPublishedRealtime()
                && clockSource == KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE && stateCode == KIRIN_SIGNAL_STATE_ACTIVE
                && (numFrames > 0 ? optionalInputFrames != 0
                    : liveCompare.contentHold.generation() == liveCompare.stopSeen
                        && ! liveCompare.gaps.observe (callbackNanos != 0 ? callbackNanos : hypha::live_compare::callbackWallNanos(),
                                                      0, preparedFormat.sampleRate)),
            hostProcessHeartbeatValue(), liveCompare.formatGeneration.load (std::memory_order_acquire),
            liveCompare.hostResetGeneration.load (std::memory_order_acquire), liveCompare.authority.ticket()))
    {
        processComparisonPaths (buffer, processClock, measurementTimelineActive, bypassed, nonRealtimeMode, true);
        return;
    }
    if (!work.ran && projectWatch)
    {
        liveCompare.w5Watch.invalidThrough.store (hostProcessHeartbeatValue(), std::memory_order_release);
        liveCompare.w5Watch.linearCurrentGeneration.store (0, std::memory_order_release);
    }
    if (!work.ran)
        processComparisonPaths (buffer, processClock, measurementTimelineActive, bypassed, nonRealtimeMode);
    pushPairedAnalysis (optionalInputFrames, (uint32_t) numCh, windowStartFrame);
}
