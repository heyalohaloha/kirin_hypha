#pragma once

#include <atomic>
#include <cstdint>

namespace hypha::live_compare
{
// END closes the user's comparison as soon as request() is accepted. This object tracks only
// the remaining audio return, not UI lifetime. The ring/renderer lease stays alive for its fade.
// An eligible audio block acknowledges actual unity; offline, bypass or another output owner never
// does. While no callback comes (the DAW stopped) nothing sounds, so after a short quiet the message
// thread finishes the return (quietSince); the first block after it rises at once (INV-LC14).
// Re-entry waits for that receipt, not another END click.
inline bool quietSince (std::uint64_t lastCallback, std::uint64_t now) noexcept
{ return lastCallback == 0 || (now >= lastCallback && now - lastCallback >= 500'000'000); }

namespace detail
{
// The quiet service and audio callback may both have accepted the same old token.
// Only its immediate predecessor can be replaced; an old callback cannot erase a
// completed later END, and an unknown token cannot skip a generation. One CAS,
// no spin/wait or allocation on the audio thread.
inline bool publishCompletionReceipt (std::atomic<std::uint64_t>& receipt, std::uint64_t token) noexcept
{
    if (token == 0) return false;
    auto expected = token - 1;
    return receipt.compare_exchange_strong (expected, token, std::memory_order_release,
                                            std::memory_order_relaxed);
}
static_assert (std::atomic<std::uint64_t>::is_always_lock_free, "END receipt must be lock-free");
}

class Completion
{
public:
    std::uint64_t request() noexcept
    {
        if (! pending()) requested.fetch_add (1, std::memory_order_acq_rel);
        return command();
    }
    std::uint64_t command() const noexcept { return requested.load (std::memory_order_acquire); }
    bool pending() const noexcept { return command() != completed.load (std::memory_order_acquire); }
    std::uint64_t receipt() const noexcept { return completed.load (std::memory_order_acquire); }

    void observe (std::uint64_t token, bool eligible, bool preAudible, float actualPostGain) noexcept
    {
        if (token != 0 && token == command() && eligible && ! preAudible && actualPostGain == 1.0f)
            (void) detail::publishCompletionReceipt (completed, token);
    }
    // Message thread, only after quietSince: no audio callback can hear the return.
    void complete (std::uint64_t token) noexcept
    { if (token != 0 && token == command()) (void) detail::publishCompletionReceipt (completed, token); }

private:
    std::atomic<std::uint64_t> requested { 0 }, completed { 0 };
};
}
