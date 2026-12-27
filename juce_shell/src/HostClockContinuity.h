#pragma once
#include "live_compare/LiveCompareLoop.h"
#include <cstdint>
#include <limits>

namespace hypha
{
// Ableton Live 10 (VST3, 2026-12-23, 48 kHz / 512 frames) reports projectTimeSamples as the
// floor of a floating position: about one block in four reads exactly one sample low while the
// audio is contiguous. Read literally, every such block ends the playback pass, so PRE and POST
// never share an interval, so their difference never appears.
//
// The error is one-sided, so the highest origin seen in a run is the true one:
//   one sample below the expected position  -> the same run, keep the expected position
//   one sample above it                     -> the run began on a low reading, adopt it once
//   anything else                           -> a real move, taken as reported
// A shift that stays is a move too: after maximumHeldBlocks the reported position is taken.
// Serial Audio Thread only. No allocation, lock, wait or tolerance on any later comparison.
class HostClockContinuity
{
public:
    live_compare::CycleRangeGate cycleRange; // Audio Thread, with each block's host report

    // A held difference that never returns is a real move. The two roles then key their blocks one sample
    // apart, so no difference is shown at all until both agree again; a wrong number is never shown.
    static constexpr int maximumHeldBlocks = 32;

    std::int64_t align (bool playing, bool hasPosition, std::int64_t position, int frames) noexcept
    {
        if (! playing || ! hasPosition || frames <= 0
            || position > std::numeric_limits<std::int64_t>::max() - frames)
        {
            reset();
            return position;
        }
        const bool low = valid && expected > std::numeric_limits<std::int64_t>::min()
            && position == expected - 1;
        if (low && held < maximumHeldBlocks)
        {
            ++held;
            position = expected;
        }
        else
            held = 0;
        // expected == max is unreachable here unless the host itself reported it.
        valid = position <= std::numeric_limits<std::int64_t>::max() - frames;
        expected = valid ? position + frames : 0;
        return position;
    }
    void reset() noexcept { expected = 0; held = 0; valid = false; }

private:
    std::int64_t expected = 0;
    int held = 0;
    bool valid = false;
};
}
