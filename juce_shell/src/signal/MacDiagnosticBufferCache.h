#pragma once
// Standard C++ only: the isolated contract builds this without JUCE (kirin_isolated_mac_diagnostic_buffer_cache).
#include <cstdint>
#include <utility>
namespace hypha::signal_product
{
using Word = std::uint64_t;
// Separate evidence: a device buffer is not a qualified DAW processing setting.
struct MacDeviceBufferCandidate
{
    std::uint32_t deviceFrames {};
    Word deviceIdentity {}, generation {}, observedAtNs {};
};
// Keep a HAL-only observation separate from the configured pair/ABI. It may
// improve the report for this preparation, but must not fill HostEvidence::buffer.
inline bool currentMacBufferCandidate (const MacDeviceBufferCandidate& c, Word prepare, Word now) noexcept
{
    return c.deviceFrames > 0 && c.deviceFrames <= 4096 && c.deviceIdentity != 0
        && prepare != 0 && c.generation == prepare && c.observedAtNs != 0
        && now >= c.observedAtNs && now - c.observedAtNs <= 250'000'000u;
}
// One processor/message thread. This cache is for a blocked-state diagnostic only;
// never reuse it for readHostBuffer, starting a measurement, or a separate AU.
class MacDiagnosticBufferCache
{
public:
    struct Key
    {
        Word process {}, prepare {}, device {};
        unsigned wrapper {};
        double rate {};

        bool same (const Key& other) const noexcept
        {
            return process == other.process && prepare == other.prepare && device == other.device
                && wrapper == other.wrapper && rate == other.rate;
        }
    };

    template <typename Read>
    MacDeviceBufferCandidate sample (Key requested, Word now, Read&& read)
    {
        visited = true;
        if (! now || ! requested.process || ! requested.prepare)
        {
            reset();
            return {};
        }
        if (! key.same (requested))
        {
            reset();
            key = requested;
        }
        // A different monotonic epoch never reuses a previous observation.
        if (lastAttempt && now < lastAttempt)
        {
            reset();
            return {};
        }
        constexpr Word retryNs = 250'000'000u;
        if (! lastAttempt || now - lastAttempt >= retryNs)
        {
            lastAttempt = now;
            candidate = read(); // an unsuccessful refresh replaces the old observation
        }
        return candidate; // observedAtNs is written by HAL only, never by this cache
    }

    void beginTick() noexcept { visited = false; }
    void endTick() noexcept
    {
        // If the normal stopped route wasn't reached (playing, no callback,
        // reprepare or a different route), do not carry a positive across it.
        if (! visited) reset();
    }

private:
    void reset() noexcept { key = {}; lastAttempt = 0; candidate = {}; }
    Key key {};
    Word lastAttempt {};
    MacDeviceBufferCandidate candidate {};
    bool visited {};
};
}
