#pragma once
#include "../../../crates/kirin_hypha_ffi/include/kirin_hypha_w5.h"
#include <atomic>
#include <cstdint>

namespace hypha::live_compare
{
// One PRE Audio Thread publishes a whole accepted span, before first PCM release.
// Readers make one bounded attempt; an overlap is absence of evidence, never a retry.
class W5PreCoveragePublication
{
public:
    void store (const KirinW5PreCoverage& value) noexcept
    {
        const auto s = sequence.load (std::memory_order_relaxed);
        sequence.store (s + 1, std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_release);
        ownerA.store (value.owner[0], std::memory_order_relaxed);
        ownerB.store (value.owner[1], std::memory_order_relaxed);
        generation.store (value.generation, std::memory_order_relaxed);
        first.store (value.first_serial, std::memory_order_relaxed);
        last.store (value.last_serial, std::memory_order_relaxed);
        start.store (value.start, std::memory_order_relaxed);
        end.store (value.end, std::memory_order_relaxed);
        sequence.store (s + 2, std::memory_order_release);
    }

    bool read (KirinW5PreCoverage& out) const noexcept
    {
        const auto s = sequence.load (std::memory_order_acquire);
        if ((s & 1u) != 0) return false;
        const KirinW5PreCoverage value {
            { ownerA.load (std::memory_order_relaxed), ownerB.load (std::memory_order_relaxed) },
            generation.load (std::memory_order_relaxed), first.load (std::memory_order_relaxed),
            last.load (std::memory_order_relaxed), start.load (std::memory_order_relaxed),
            end.load (std::memory_order_relaxed)
        };
        std::atomic_thread_fence (std::memory_order_acquire);
        if (!value.generation || sequence.load (std::memory_order_relaxed) != s) return false;
        out = value;
        return true;
    }
private:
    std::atomic<std::uint64_t> sequence { 0 }, ownerA { 0 }, ownerB { 0 }, generation { 0 }, first { 0 }, last { 0 };
    std::atomic<std::int64_t> start { 0 }, end { 0 };
};
}
