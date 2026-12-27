#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <cstdint>

namespace hypha::tests
{
// A real DAW wrapper names its engine clock in every callback, playing or stopped: VST3 continuous
// time, the AU render time or the AAX engine clock. It advances once a cycle, the same for PRE and
// POST, and never folds with the project position. LIVE compare refuses a host that names none
// (INV-LC3), so a synthetic host that stands for an ordinary DAW has to name it too.
struct FixtureEngineClock
{
    int source = 1; // 1 VST3 continuous, 2 AU render, 3 AAX engine
    std::int64_t samples = 0;
    // VST3 only: REAPER and Cubase (ASIO-Guard) process an ordinary track as prefetch, not realtime.
    static inline bool prefetchHost = false;

    void name (juce::AudioPlayHead::PositionInfo& info) const
    {
        info.setKirinAuxiliaryClockSource (source);
        info.setKirinAuxiliaryClockSamples (samples);
        // The VST3 wrapper also names each block's ProcessContext (patch 0020): without it the
        // transport reads as absent; a prefetch block reports playback but cannot witness a stop.
        if (source != 1) return;
        info.setKirinVst3TransportContextPresent (true);
        info.setKirinVst3StopContextPresent (! prefetchHost);
    }
    void advance (int frames) noexcept { samples += frames; }
};
}
