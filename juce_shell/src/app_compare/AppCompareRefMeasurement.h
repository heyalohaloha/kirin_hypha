#pragma once

#include "AppCompareMatch.h"
#include "../reference_audition/ReferenceTargetPeakWindow.h"

namespace hypha::app_compare
{
// Own one instance per source on the analysis worker, never the DAW callback.
// Source/format/gap invalidation is supplied by the owning capture/monitor
// generation; the two sources need equal windows, not aligned song positions.
class RefMeasurement
{
public:
    void reset (std::uint64_t nextEpoch) noexcept
    {
        meter.reset();
        rate = channels = 0;
        epoch = nextEpoch;
    }

    bool push (const float* pcm, int frames, int nextRate, int nextChannels,
               std::uint64_t currentEpoch)
    {
        if (epoch == 0 || epoch != currentEpoch)
            return false;
        if (pcm == nullptr || frames < 1 || frames > 4096
            || (nextRate != 44100 && nextRate != 48000 && nextRate != 96000)
            || (nextChannels != 1 && nextChannels != 2)
            || (rate != 0 && (rate != nextRate || channels != nextChannels)))
        {
            reset (0); // caller needs a new comparison epoch
            return false;
        }

        for (int i = 0; i < frames * nextChannels; ++i)
            if (! std::isfinite (pcm[i]))
            {
                reset (0);
                return false;
            }
        rate = nextRate;
        channels = nextChannels;
        meter.push (pcm, frames, rate, channels);
        return true;
    }

    // The latest `ticks` of 100 ms this side was heard for.
    MatchFacts facts (unsigned ticks = matchWindowTicks) const
    {
        const auto levels = meter.levels (static_cast<int> (ticks));
        return { levels.lufs, meter.window (static_cast<int> (ticks)),
                 static_cast<unsigned> (levels.blocks),
                 static_cast<unsigned> (levels.gatedBlocks), epoch, static_cast<unsigned>(rate) };
    }

private:
    reference_audition::TargetPeakWindow meter;
    std::uint64_t epoch = 0;
    int rate = 0, channels = 0;
};
}
