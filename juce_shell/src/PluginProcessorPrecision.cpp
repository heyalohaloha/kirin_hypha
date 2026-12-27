#include "PluginProcessor.h"
#include "app_compare/AppNativeClock.h"
#include <cstring>
#include <cmath>

bool KirinHyphaProcessorBase::supportsDoublePrecisionProcessing() const { return true; }

void KirinHyphaProcessorBase::preparePrecisionScratch (int frames, int channels)
{
    precisionScratchFrames = precisionScratchChannels = 0;
    precisionPointers.fill (nullptr);
    precisionView.setDataToReferTo (precisionPointers.data(), 0, 0);
    if (! isUsingDoublePrecision() || channels < 1 || channels > 2)
    {
        std::vector<float>().swap (precisionScratch);
        return;
    }
    precisionScratch.assign (static_cast<size_t> (frames) * static_cast<size_t> (channels), 0.0f);
    for (int ch = 0; ch < channels; ++ch)
        precisionPointers[static_cast<size_t> (ch)] = precisionScratch.data() + static_cast<size_t> (ch) * static_cast<size_t> (frames);
    precisionScratchFrames = frames;
    precisionScratchChannels = channels;
}

void KirinHyphaProcessorBase::processBlock (juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi)
{
    const auto watchStart = hypha::live_compare::callbackWallNanos();
    juce::ScopedNoDenormals noDenormals;
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    appNativeWrite = {};
    const hypha::app_compare::PostAppNativeAuditionWitness::Block appOutput (
        role == Role::Post ? &postAppNativeAudition : nullptr, hostProcessHeartbeat);
   #endif
    const int channels = getTotalNumInputChannels(), frames = buffer.getNumSamples();
    const int outputs = getTotalNumOutputChannels(), actual = buffer.getNumChannels();
    if (handleEmptyVst3ParameterFlush (frames, channels, actual, outputs)) return;
    for (int ch = channels; ch < juce::jmin (actual, outputs); ++ch) buffer.clear (ch, 0, frames);
    const bool offline = isNonRealtime();
    const auto unavailable = [&] {
        return processSignalReleaseOnly (buffer, SignalEnd::noAudioPath, offline);
    };
    if (hyphaHandle == nullptr || actual < juce::jmax (channels, outputs))
    {
        if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
        noteHostBlockWithoutPostAppOutput();
   #endif
        unavailable();
        return;
    }
    if (channels < 1 || channels > 2 || channels != precisionScratchChannels
        || frames > precisionScratchFrames)
    {
        if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
        // A released publication can leave a valid POST protection tail.
        // Losing the f32 scratch does not grant the normal output before it ends.
        if (unavailable()) // includes a continuing return fade after owner retirement
        {
            kirin_hypha_set_signal_state (hyphaHandle, KIRIN_SIGNAL_STATE_INACTIVE);
            feedNoMeasurement (static_cast<std::uint32_t> (channels > 0 ? channels : 0));
            return;
        }
        if (channels > 0)
        {
            kirin_hypha_note_oversized_drop (hyphaHandle, static_cast<uint64_t> (frames) * static_cast<uint64_t> (channels));
            feedNoMeasurement (static_cast<uint32_t> (channels));
        }
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
        // More frames than the float view holds: the App cannot be written, and the DAW is not what was chosen.
        const bool silent = role == Role::Post && ! offline && ! isHostRecording() && appRefOutput.silentInstead();
        if (silent) buffer.clear();
        noteHostBlockWithoutPostAppOutput (silent);
   #endif
        return;
    }
    {
        auto clock = readHostProcessClock (frames);
        clock.watchIngressNanos = watchStart;
        // The qualified path writes/clears these actual doubles before a
        // POST receipt can move to PRE, not a temporary f32 projection.
        if (processSignalNative (buffer, clock))
        {
            if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
            return;
        }
        signalDoubleClock = clock;
    }
    for (int ch = 0; ch < channels; ++ch)
        for (int frame = 0; frame < frames; ++frame)
            precisionPointers[static_cast<size_t> (ch)][frame] = static_cast<float> (buffer.getSample (ch, frame));
    // Mono/stereo uses JUCE's embedded channel-pointer array, with no heap allocation.
    precisionView.setDataToReferTo (precisionPointers.data(), channels, frames);
    signalFromNativeDouble = true;
    processBlock (precisionView, midi);
    signalFromNativeDouble = false;
    signalDoubleClock.reset();
    bool appFromSilence = false;
    if (offline) return; // Metering uses the float view, never the exported native samples.
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    appFromSilence = appNativeWrite.fromSilence;
    const bool appWasStaged = role == Role::Post && postAppNativeAudition.hasStaged();
    bool audibleAppWritten = false;
   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    if (appNativeWrite.wrote && hypha::app_compare::testAppWriteDelay)
        hypha::live_compare::testCallbackNanos.fetch_add (std::exchange (hypha::app_compare::testAppWriteDelay, 0));
   #endif
    if (role == Role::Post && ! appRefOutput.authorizeNative (appNativeWrite, &hypha::app_compare::appCallbackNanos))
    {
        postAppNativeAudition.stage (0);
        if (appRefOutput.silentInstead()) // the App stays chosen: its missing block is silence, never the DAW
            buffer.clear();
        return;
    }
   #endif
    for (int ch = 0; ch < channels; ++ch)
        for (int frame = 0; frame < frames; ++frame)
        {
            const auto original = static_cast<float> (buffer.getSample (ch, frame));
            const auto rendered = precisionView.getSample (ch, frame);
            if ((appFromSilence && rendered == 0.f) || std::memcmp (&original, &rendered, sizeof (float)) != 0)
            {
                buffer.setSample (ch, frame, static_cast<double> (rendered));
               #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
                if (appWasStaged && ! audibleAppWritten)
                    audibleAppWritten = rendered != 0.f && std::isfinite (rendered);
               #endif
            }
        }
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    // Outside APP silence equal f32 projections leave the native bits alone.
    // Matching those projections is not a write to the native buffer.
    if (appWasStaged && ! audibleAppWritten) postAppNativeAudition.stage (0);
   #endif
}
