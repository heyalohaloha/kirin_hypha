#pragma once

#include "LiveCompareBlockClock.h"

#include <algorithm>
#include <cstdint>

namespace hypha::live_compare
{
struct LoopCycleReading
{
    std::int64_t samples = 0; // the latest wrap
    bool known = false, changed = false;
    bool exact = false; // every wrap so far went back by the same whole number of samples

    // As published: negative while the laps differ, so that nothing takes the length for a modulus.
    std::int64_t published() const noexcept { return ! known ? 0 : exact ? samples : -samples; }
};

// Two published lengths can be of one range: the same number, or one sample apart where the laps differ.
inline bool lapsAgree (std::int64_t a, std::int64_t b) noexcept
{
    if (a == 0 || b == 0) return false;
    if (a > 0 && b > 0) return a == b;
    const auto difference = (a < 0 ? -a : a) - (b < 0 ? -b : b);
    return difference >= -1 && difference <= 1;
}

// The laps of one unedited range. At most tempos it is no whole number of samples, and a host that keeps the exact
// musical place then goes back by one of two neighbouring numbers.
struct MeasuredLaps
{
    std::int64_t last = 0;
    bool known() const noexcept { return last != 0; }
    bool exact() const noexcept { return known() && shortest == longest; }
    bool admits (std::int64_t lap) const noexcept
    { return lap > 0 && (! known() || (lap >= longest - 1 && lap <= shortest + 1)); }
    void take (std::int64_t lap) noexcept
    {
        shortest = known() ? std::min (shortest, lap) : lap;
        longest = known() ? std::max (longest, lap) : lap;
        last = lap;
    }
    std::int64_t published() const noexcept { return exact() ? last : -last; }

private:
    std::int64_t shortest = 0, longest = 0;
};

// A chunk's own reports measure the lap as the host made it; the positions named inside it repeat the lap before.
inline std::int64_t publishedLap (const LoopCycleReading& cycle, std::int64_t chunkLap) noexcept
{ return ! cycle.known || chunkLap < 0 ? chunkLap : cycle.published(); }

// Measures the exact native-sample wrap from successive host positions. PPQ only validates that
// the discontinuity was the advertised loop; it is never rounded into a sample length.
class LoopCycleMeter
{
public:
    LoopCycleReading observe (const BlockClock& block, double rate) noexcept
    {
        const bool usable = block.playing && block.clockValid && block.projectValid
            && block.frames > 0 && ! block.afterGap && block.loop.usable (rate);
        if (! usable)
        {
            reset();
            return {};
        }
        if (havePrevious)
        {
            std::int64_t nextClock = 0, linearEnd = 0;
            if (! checkedClockAdd (clock, frames, nextClock)
                || ! checkedClockAdd (project, frames, linearEnd)
                || block.clock != nextClock || ! loop.sameRange (block.loop)
                || ! loopPositionMatches (loop, project, frames, block.loop, block.project, rate))
            {
                reset();
                remember (block);
                return { 0, false, true };
            }
            // One sample back is no lap: the report after positions named across a wrap corrects them by as much.
            if (block.project < linearEnd - 1)
            {
                std::int64_t measured = 0;
                if (! checkedClockSubtract (linearEnd, block.project, measured) || ! laps.admits (measured))
                {
                    reset();
                    remember (block);
                    return { 0, false, true };
                }
                laps.take (measured);
            }
        }
        remember (block);
        return { laps.last, laps.known(), false, laps.exact() };
    }

    void reset() noexcept { *this = {}; }

private:
    void remember (const BlockClock& block) noexcept
    {
        clock = block.clock;
        project = block.project;
        frames = block.frames;
        loop = block.loop;
        havePrevious = true;
    }

    MeasuredLaps laps;
    std::int64_t clock = 0, project = 0;
    std::int32_t frames = 0;
    LoopContext loop;
    bool havePrevious = false;
};
}
