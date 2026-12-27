#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

namespace hypha::readout_reason
{
// Message-thread presentation only: reasons for known prerequisites, never
// a cause inferred from a non-finite measurement or a new numeric result.
struct ChannelState
{
    bool frameAvailable, currentAvailable, cumulativeAvailable, bypassed, stalled;
    unsigned channels;
};
inline const char* channelReason (const ChannelState& state, unsigned channel, bool cumulativeField) noexcept
{
    if (! state.frameAvailable) return "No meter frame is available.";
    if (state.channels > 0 && channel >= state.channels) return "This channel is not present.";
    if (cumulativeField)
        return state.cumulativeAvailable ? nullptr : "No meter session is available.";
    if (state.bypassed) return "BYPASSED";
    if (state.stalled) return "Meter stalled. Check DAW playback.";
    if (! state.currentAvailable) return "No readings. Check DAW playback.";
    // A missing value despite these prerequisites has no established reason.
    return nullptr;
}
class Regions
{
public:
    void clear() noexcept { count = 0; }
    void note (juce::Rectangle<int> area, const char* reason) noexcept
    {
        if (reason && ! area.isEmpty() && count < entries.size())
            entries[count++] = { area, reason };
    }
    juce::String at (juce::Point<int> point) const
    {
        for (std::size_t i = count; i > 0; --i)
            if (entries[i - 1].area.contains (point))
                return entries[i - 1].reason;
        return {};
    }
private:
    struct Entry { juce::Rectangle<int> area; const char* reason {}; };
    // Eight channel peak/clip cells or six RUN rows with two readouts; no heap
    // growth during repaint. Only one body owns these regions at a time.
    std::array<Entry, 24> entries {};
    std::size_t count = 0;
};
}
