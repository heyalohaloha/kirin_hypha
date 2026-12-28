#pragma once

#include <atomic>
#include <cstdint>

namespace hypha::live_compare
{
// The stable host delay is an independent fact from project-address K. A new linear
// admission after a seek can keep or lose K evidence while this delay still changes.
class BlindReaperDelay
{
public:
    bool observe (std::uint32_t trial, bool certified, std::uint32_t delay) noexcept
    {
        if (trial != epoch) { epoch = trial; haveDelay = false; }
        if (trial == 0 || ! certified) return false;
        const bool changed = haveDelay && delay != previous;
        previous = delay; haveDelay = true;
        if (changed) revision.fetch_add (2, std::memory_order_release);
        return changed;
    }

    // Preserve the low bit of the independent content-correction seqlock.
    std::uint64_t correction (std::uint64_t content) const noexcept
    { return content + revision.load (std::memory_order_acquire); }

private:
    std::atomic<std::uint64_t> revision { 0 };
    std::uint32_t epoch = 0, previous = 0;
    bool haveDelay = false;
};
}
