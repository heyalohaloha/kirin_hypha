#pragma once
#include "../live_compare/CallbackWallClock.h"
#include <atomic>
#include <cstdint>

namespace hypha::signal_product
{
// The caller reads its clock before it reads a tick, so the audio thread may have finished a
// newer block in between. Only then read the clock again: a tick still ahead of it is refused
// as before, and the age limit is counted from the newer reading.
inline std::uint64_t clockAfter (std::uint64_t tick, std::uint64_t now) noexcept
{ return tick > now ? live_compare::callbackWallNanos() : now; }

// Every callback of the pair ended less than 100 ms ago. None yet, or a real gap, is false.
template <std::size_t Sides>
bool callbacksFresh (const std::atomic<std::uint64_t> (&ticks)[Sides], std::uint64_t now) noexcept
{
    for (const auto& tick : ticks)
    {
        const auto t = tick.load();
        const auto at = clockAfter (t, now);
        if (! t || at < t || at - t >= 100000000) return false;
    }
    return true;
}
}
