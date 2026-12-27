#pragma once
#include "../HostProcessClock.h"
#include <limits>

namespace hypha::live_compare
{
// Audio thread, per processor. A parameter-only notification can preserve
// the previous Watch window, but never supplies samples or clock evidence.
// A missing callback, different route or transport boundary ends that window.
class ReaperWatchFlush
{
public:
    bool observe (const HostProcessClock& c, int frames, int channels, bool eligible,
                  std::uint64_t callback, std::uint64_t format, std::uint64_t reset,
                  std::uint64_t ticket) noexcept
    {
        const bool linear = eligible && c.hasPosition && c.playing && ! c.loop.active
            && c.auxiliary.source == AuxiliaryClockSource::vst3Continuous
            && (channels == 1 || channels == 2);
        const auto adjacent = callback > last && callback - last == 1;
        last = callback;
        if (frames == 0 && linear && armed && adjacent && format == epoch && reset == discontinuity
            && ticket == authority && channels == count && c.positionSamples == end && c.clockSource == pcm.clockSource
            && c.presentationSource == pcm.presentationSource
            && c.inputPresentationValid == pcm.inputPresentationValid
            && c.outputPresentationValid == pcm.outputPresentationValid
            && (! c.inputPresentationValid || c.inputPresentationSamples == pcm.inputPresentationSamples)
            && (! c.outputPresentationValid || c.outputPresentationSamples == pcm.outputPresentationSamples)
            && c.loop.sameRange (pcm.loop))
            return true;
        armed = linear && frames > 0
            && c.positionSamples <= std::numeric_limits<std::int64_t>::max() - frames;
        if (armed)
        {
            pcm = c;
            end = c.positionSamples + frames;
            count = channels;
            authority = ticket;
            epoch = format;
            discontinuity = reset;
        }
        return false;
    }

private:
    HostProcessClock pcm {};
    std::int64_t end = 0;
    std::uint64_t last = 0, epoch = 0, discontinuity = 0, authority = 0;
    int count = 0;
    bool armed = false;
};
}
