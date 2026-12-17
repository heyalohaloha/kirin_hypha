#pragma once
#include "LiveCompareBlockClock.h"
namespace hypha::live_compare
{
inline void nameAaxWrapProject (BlockClock& block, double rate) noexcept
{
    // Pro Tools reports one transport position per cycle and compensates an insert's position by
    // the delay before it, so for K samples after every loop wrap POST's position lies before the
    // loop start: it is the delayed tail of the previous lap, and its audio is that tail. Name it
    // so. The wrap then happens where this position crosses the loop end, K samples after PRE's,
    // which is what the pair proof, the loop cycle and the ring anchor already expect. Only the
    // comparison's block is renamed; capture and Record keep the host's own position.
    if (block.projectValid && block.loop.active
        && block.loop.usable (rate) && block.loop.ppq < block.loop.start)
    {
        const auto length = block.loop.end - block.loop.start;
        const auto laps = std::ceil ((block.loop.start - block.loop.ppq) / length);
        const auto correction = laps * length;
        const auto samples = correction * 60.0 * rate / block.loop.bpm;
        const auto wrappedPpq = block.loop.ppq + correction;
        std::int64_t wrappedProject = 0;
        if (!std::isfinite (laps) || !std::isfinite (samples) || !std::isfinite (wrappedPpq)
            || laps < 1.0 || samples < 0.0 || samples >= 9007199254740992.0
            || !checkedClockAdd (block.project, static_cast<std::int64_t> (std::llround (samples)), wrappedProject))
        {
            block.projectValid = false;
            return;
        }
        block.loop.ppq = wrappedPpq;
        block.project = wrappedProject;
    }
}
}
