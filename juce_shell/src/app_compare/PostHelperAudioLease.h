#pragma once

#include <chrono>
#include <cstdint>

namespace hypha::app_compare
{
// A worker-local liveness check, not an OS permission or output witness.
// Accept forwards only from the one currently admitted generation.
class PostHelperAudioLease final
{
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    static constexpr auto noAudioLimit = std::chrono::milliseconds(750);

    constexpr bool start(std::uint64_t generation, Time now) noexcept
    {
        if (generation == 0 || generation <= lastGeneration || active)
            return false;
        active = true;
        lastGeneration = generation;
        expires = now + noAudioLimit;
        return true;
    }

    constexpr bool isLive(std::uint64_t generation, Time now) const noexcept
    {
        return active && generation == lastGeneration && now < expires;
    }

    // Silence is not a loss: a later block from the same admitted generation
    // makes it live again. A lapsed lease still authorizes nothing by itself.
    constexpr bool forwarded(std::uint64_t generation, Time now) noexcept
    {
        if (! active || generation != lastGeneration)
            return false;
        expires = now + noAudioLimit;
        return true;
    }

    constexpr void end(std::uint64_t generation) noexcept
    {
        if (generation == lastGeneration)
            active = false;
    }

private:
    std::uint64_t lastGeneration = 0;
    Time expires {};
    bool active = false;
};
}
