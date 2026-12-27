#pragma once
#include "live_compare/LiveCompareLoopGuidance.h"
#include "kirin_hypha_ffi.h"

namespace hypha::pairing_loop_text
{
inline const char* status (live_compare::LoopPairingBlock block) noexcept
{
    switch (block)
    {
        case live_compare::LoopPairingBlock::auCycle: return "Restart playback once to compare";
        case live_compare::LoopPairingBlock::auCycleShort: return "Cycle under 0.25 s: use a longer range to compare";
        case live_compare::LoopPairingBlock::aaxLoop: return "Loop Playback on: turn it off to compare";
        case live_compare::LoopPairingBlock::none: return "";
    }
    return "";
}
inline const char* analysisStatus (std::uint8_t state, live_compare::LoopPairingBlock block) noexcept
{
    // A POST with no clock turns from preparing into unavailable after the 2 s display budget
    // while the looped range is still the reason: the way out stays on screen.
    if (state == KIRIN_SPECTRUM_WARMING_UP
        || (state == KIRIN_SPECTRUM_UNAVAILABLE && block != live_compare::LoopPairingBlock::none)
        || (live_compare::isAuCycle (block)
            && (state == KIRIN_SPECTRUM_ACTIVE || state == KIRIN_SPECTRUM_HIDDEN)))
        return status (block);
    return ""; // Preserve missing pair and occupied-slot reasons, and unavailable without a loop.
}
}
