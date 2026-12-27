#pragma once
#include <cstdint>

namespace hypha::host_identity
{
// Windows message-thread metadata retries only. Never holds a positive fact,
// moves an output gate, or polls a device or the audio callback.
struct FailedProbeCadence
{
    static constexpr std::uint64_t delayNs = 250'000'000;
    bool due (std::uint64_t now) noexcept
    {
        if (! now) return false;
        if (last && now < last) { last = 0; return false; }
        if (last && now - last < delayNs) return false;
        last = now;
        return true;
    }
private:
    std::uint64_t last {};
};
}
