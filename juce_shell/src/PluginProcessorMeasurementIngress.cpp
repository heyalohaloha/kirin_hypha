#include "PluginProcessor.h"
#include "kirin_hypha_watch_metadata.h"

void KirinHyphaProcessorBase::serviceW5Selection()
{
    const juce::ScopedLock lock (handleLock);
    if (liveCompare.clockAuthority == static_cast<std::uint8_t> (hypha::live_compare::ClockAuthority::certifiedProject))
        liveCompare.preparation.serviceW5 (hyphaHandle, static_cast<unsigned> (getTotalNumInputChannels()),
            hypha::live_compare::w5ProcessId(), liveCompare.authority.ticket(), liveCompare.formatGeneration.load());
}

bool KirinHyphaProcessorBase::w5OrdinaryWatch() noexcept
{
    using namespace hypha::live_compare;
    if (wrapperType != juce::AudioProcessor::wrapperType_VST3
        || liveCompare.clockAuthority != static_cast<std::uint8_t> (ClockAuthority::certifiedProject)
        || liveCompare.candidate.isolated.load() || liveCompare.candidate.tail.load()
        || liveCompare.candidate.receiver.hasPublishedRealtime() || liveCompare.authority.restoring()
        || localBlindProductSession.hasPublishedRealtime()) return false;
    if (role == Role::Pre) {
        bool ready = false;
        liveCompare.ring.withRealtime ([&] (SharedRingMapping& mapping) {
            if (auto* ring = mapping.ring())
                ready = ring->header.w5Channels.load() != 0 && !ring->header.ownerClosed.load()
                    && !ring->header.demand.load() && !ring->header.candidate.readers.load();
        });
        return ready;
    }
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController && referenceAuditionController->hasW5Output()) return false;
#endif
    return liveCompare.preparation.w5.hasPublishedRealtime() && !liveCompare.sessionActive.load()
        && !liveCompare.completion.pending() && !liveCompare.ring.hasPublishedRealtime()
        && !liveCompare.blind.command().active() && liveCompare.postActual.load() == 1.0f;
}

// Common AU/VST3/AAX input transaction extracted before adding deferred AAX analysis.
bool KirinHyphaProcessorBase::feedMeasurementInput (const juce::AudioBuffer<float>& buffer,
    const hypha::HostProcessClock& clock, int windowStartFrame, int windowEndFrame,
    int64_t windowPositionSamples, uint64_t windowNumFrames, bool forceTakeStartEpoch, hypha::live_compare::W5Work* watch)
{
    const int numCh = buffer.getNumChannels();
    const size_t needed = (size_t) windowNumFrames * (size_t) numCh;
    if (numCh > 0 && needed <= scratchCapacitySamples)
    {
        // Read original A into the prepare-time scratch. No output write or RT allocation.
        size_t idx = 0;
        for (int f = windowStartFrame; f < windowEndFrame; ++f)
            for (int ch = 0; ch < numCh; ++ch)
                interleaveScratch[idx++] = buffer.getReadPointer (ch)[f];
        // Keep the in-plug-in path and its native clock. Only the optional, exact local
        // Watch route enables the same tap with the editor closed. Never export a bounce.
        const bool externalVu = ! isNonRealtime() && numCh <= 2 && kirin_hypha_watch_vu_wanted (hyphaHandle);
        const auto externalTime = externalVu ? hypha::live_compare::callbackWallNanos() : 0;
        vuLiveTap.push (interleaveScratch.data(), (int) windowNumFrames, numCh, clock.playing, clock.hasPosition,
                        windowPositionSamples, clock.callbackNanos != 0 ? clock.callbackNanos
                                                                        : hypha::live_compare::callbackWallNanos(),
                        externalVu);
        if (externalVu)
        {
            const auto vu = vuLiveTap.reading();
            kirin_hypha_watch_vu_publish (hyphaHandle, externalTime,
                static_cast<std::uint8_t> (vu.coherent && vu.feeding ? vu.channels : 0),
                vu.needles[0].value, vu.needles[1].value, vu.needles[0].velocity, vu.needles[1].velocity, vu.aheadSeconds);
        }
        else if (kirin_hypha_watch_vu_wanted (hyphaHandle))
            kirin_hypha_watch_vu_publish (hyphaHandle, 0, 0, 0, 0, 0, 0, 0);
        const auto auxiliary = hypha::offsetAuxiliaryClock (clock.auxiliary, (std::uint64_t) windowStartFrame);
        if (spaceLiveTap.enabled() && ! isNonRealtime())
        {
            // Display-only continuity; capture below keeps the unmodified host report.
            hypha::live_compare::BlockClock displayClock;
            displayClock.clock = auxiliary.samples; displayClock.clockValid = auxiliary.valid;
            displayClock.clockBasis = (std::uint8_t) hypha::live_compare::clockBasisFor (auxiliary.source);
            displayClock.clockAuthority = liveCompare.clockAuthority;
            displayClock.maximumDelaySamples = liveCompare.maximumDelaySamples;
            displayClock.project = windowPositionSamples; displayClock.projectValid = clock.hasPosition;
            displayClock.frames = (std::int32_t) windowNumFrames; displayClock.playing = clock.playing;
            displayClock.loop = clock.loop;
            displayClock.presentationSource = clock.presentationSource;
            displayClock.outputPresentationValid = clock.outputPresentationValid;
            displayClock.outputPresentationSamples = clock.outputPresentationSamples;
            spaceLiveTap.push (interleaveScratch.data(), (int) windowNumFrames, numCh, clock.playing, clock.hasPosition,
                               windowPositionSamples, clock.callbackNanos != 0 ? clock.callbackNanos
                                                                               : hypha::live_compare::callbackWallNanos(),
                               clock.clockSource, liveCompare.hostResetGeneration.load (std::memory_order_acquire),
                               wrapperType == juce::AudioProcessor::wrapperType_AAX ? &displayClock : nullptr);
        }
        else spaceLiveTap.interrupt();
        // A Keep's later pass is a LOOP wrap only when the host's own loop range names the return.
        kirin_hypha_note_capture_loop_wrap (hyphaHandle, liveCompare.keepLoopWrap.observe (clock.loop, clock.playing,
            clock.hasPosition, clock.positionSamples, buffer.getNumSamples(), preparedFormat.sampleRate,
            clock.outputPresentationValid ? (std::int64_t) clock.outputPresentationSamples : 0));
        kirin_hypha_note_capture_window (hyphaHandle, clock.hasPosition, windowPositionSamples,
            windowNumFrames, clock.clockSource, clock.presentationSource,
            clock.inputPresentationValid, clock.inputPresentationSamples,
            clock.outputPresentationValid, clock.outputPresentationSamples,
            (std::uint8_t) auxiliary.source, auxiliary.valid, auxiliary.samples, forceTakeStartEpoch);
        if (watch != nullptr)
            return kirin_hypha_push_w5 (hyphaHandle, interleaveScratch.data(), (size_t) windowNumFrames,
                (uint32_t) numCh, hostProcessHeartbeatValue(), hypha::live_compare::W5Work::run, watch);
        return kirin_hypha_push_samples (hyphaHandle, interleaveScratch.data(), (size_t) windowNumFrames, (uint32_t) numCh);
    }
    // Oversize blocks keep passing through; count the loss without growing the scratch.
    if (numCh > 0 && needed > scratchCapacitySamples)
        kirin_hypha_note_oversized_drop (hyphaHandle, (uint64_t) needed);
    feedNoMeasurement ((uint32_t) numCh);
    return false;
}

// A callback that feeds nothing: the heartbeat-only keepalive, and the needle's window ends here
// (a stop, bypass or hold must not be bridged by a later block at the same position).
void KirinHyphaProcessorBase::feedNoMeasurement (uint32_t channels) noexcept
{
    vuLiveTap.interrupt();
    if (kirin_hypha_watch_vu_wanted (hyphaHandle))
        kirin_hypha_watch_vu_publish (hyphaHandle, 0, 0, 0, 0, 0, 0, 0);
    spaceLiveTap.interrupt();
    kirin_hypha_push_samples (hyphaHandle, nullptr, 0, channels);
}

void KirinHyphaProcessorBase::pushPairedAnalysis (uint64_t capturedFrames, uint32_t channels,
                                             int windowStartFrame) noexcept
{
    if (wrapperType != juce::AudioProcessor::wrapperType_AudioUnit
        && wrapperType != juce::AudioProcessor::wrapperType_AAX
        && ! (wrapperType == juce::AudioProcessor::wrapperType_VST3
            && hypha::live_compare::certifiedVst3Analysis (
                static_cast<hypha::live_compare::ClockAuthority> (liveCompare.clockAuthority.load())))) return;
    auto local = liveCompare.analysisClock.local;
    auto paired = liveCompare.analysisClock.paired;
    if (windowStartFrame < 0
        || ! hypha::live_compare::checkedClockAdd (local.start, windowStartFrame, local.start)) local.valid = false;
    if (windowStartFrame < 0
        || ! hypha::live_compare::checkedClockAdd (paired.start, windowStartFrame, paired.start)) paired.valid = false;
    // The output may now contain an explicit audition. The scratch still holds THIS callback's
    // original A. The FFI consumes its staged cardinality once; neither Watch nor Record advances.
    kirin_hypha_push_paired_analysis (hyphaHandle, capturedFrames != 0 ? interleaveScratch.data() : nullptr,
        (size_t) capturedFrames, channels, local.valid, local.start, local.revision,
        paired.valid, paired.start, paired.revision);
}
