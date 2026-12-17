#include "PluginProcessor.h"
#include <cstring>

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
    juce::ScopedNoDenormals noDenormals;
    const int channels = getTotalNumInputChannels(), frames = buffer.getNumSamples();
    const int outputs = getTotalNumOutputChannels(), actual = buffer.getNumChannels();
    for (int ch = channels; ch < juce::jmin (actual, outputs); ++ch) buffer.clear (ch, 0, frames);
    const bool offline = isNonRealtime();
    const auto unavailable = [&] {
        if (offline) signalMeasureCallback.invalidateForNativeRelease();
       #if defined (KIRIN_HYPHA_U07Q)
        return signalMeasureCallback.withoutUsableNativePath (buffer, role == Role::Post, offline);
       #else
        return ! offline && signalMeasureCallback.withoutUsableNativePath (buffer, role == Role::Post);
       #endif
    };
    if (hyphaHandle == nullptr || actual < juce::jmax (channels, outputs))
    {
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
        noteHostBlockWithoutPostAppOutput();
   #endif
        unavailable();
        return;
    }
    if (channels < 1 || channels > 2 || channels != precisionScratchChannels
        || frames > precisionScratchFrames)
    {
        if ((offline || signalMeasureCallback.hasPrepared()) && unavailable())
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
        noteHostBlockWithoutPostAppOutput();
   #endif
        return;
    }
    {
        const auto clock = readHostProcessClock();
        // The qualified path writes/clears these actual doubles before a
        // POST receipt can move to PRE, not a temporary f32 projection.
        if (processSignalNative (buffer, clock)) return;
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
    if (offline) return; // Metering uses the float view, never the exported native samples.
    for (int ch = 0; ch < channels; ++ch)
        for (int frame = 0; frame < frames; ++frame)
        {
            const auto original = static_cast<float> (buffer.getSample (ch, frame));
            const auto rendered = precisionView.getSample (ch, frame);
            if (std::memcmp (&original, &rendered, sizeof (float)) != 0)
                buffer.setSample (ch, frame, static_cast<double> (rendered));
        }
}
