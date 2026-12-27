#pragma once
#include <atomic>
#include <cstdint>

namespace hypha::live_compare
{
// INV-LC10: the content timing notice. It never changes the output; it belongs to explicit stop
// evidence, not to a callback timeout or a seek. A delayed message-thread estimate cannot
// reinstate a notice after the host has already stopped.
class ContentHold
{
public:
    std::uint64_t generation() const noexcept { return stops.load (std::memory_order_acquire); }
    void hold (std::uint64_t measuredGeneration) noexcept
    {
        // A delayed result must not erase a notice already published for a newer run.
        auto previous = heldAt.load (std::memory_order_acquire);
        while (measuredGeneration != 0 && measuredGeneration == generation()
               && previous != measuredGeneration)
            if (heldAt.compare_exchange_weak (previous, measuredGeneration,
                                               std::memory_order_acq_rel))
                break;
    }
    void clear (std::uint64_t measuredGeneration) noexcept
    { heldAt.compare_exchange_strong (measuredGeneration, 0, std::memory_order_acq_rel); }
    void stopped() noexcept { stops.fetch_add (1, std::memory_order_acq_rel); }
    bool held() const noexcept
    {
        const auto ticket = heldAt.load (std::memory_order_acquire);
        return ticket != 0 && ticket == generation();
    }
private:
    std::atomic<std::uint64_t> stops { 1 }, heldAt { 0 };
};
static_assert (std::atomic<std::uint64_t>::is_always_lock_free, "Content hold must be lock-free");
}
