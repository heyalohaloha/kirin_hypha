#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace hypha::app_compare
{
enum class WinAppPacketResult { accepted, dropped, ended };
enum class WinAppPacketEnd { none, unavailable, timeout };

// Owner must first service any already-ready packet through timestamp, age,
// discontinuity and route gates. A scheduler stall alone is not a source timeout.
constexpr bool winPacketIdleExpired (bool received, std::uint64_t nowMs, std::uint64_t lastMs) noexcept
{
    return received && nowMs - lastMs > 3000;
}

struct WinAppPacketDecision
{
    WinAppPacketResult result;
    WinAppPacketEnd end = WinAppPacketEnd::none;
};

// PCM delivery only. Called by the single producer of an already open stream.
// No output/selection decision, audio data, or permissions are carried here.
struct WinAppPacketContinuity
{
    static constexpr std::uint64_t ageLimit100ns = 2'000'000;
    static constexpr std::uint64_t recoveryLimitNs = 800'000'000;
    static constexpr std::uint64_t glitchWindowNs = 1'000'000'000;

    void noteAccepted (std::uint64_t nowNs) noexcept
    {
        lastFreshNs = nowNs;
        started = true;
        recovering = false;
    }

    WinAppPacketResult finishSubmission (std::uint64_t now, bool late) noexcept
    {
        if (late)
        {
            recovering = true;
            return !started || outsideRecovery (now) ? WinAppPacketResult::ended : WinAppPacketResult::dropped;
        }
        noteAccepted (now);
        return WinAppPacketResult::accepted;
    }

    bool recoveryExpired (std::uint64_t nowNs) const noexcept
    {
        return recovering && outsideRecovery (nowNs);
    }

    WinAppPacketDecision evaluate (std::uint64_t nowNs, std::uint64_t qpc100ns,
                                   std::uint64_t now100ns, bool complete,
                                   bool timestampError, bool discontinuity) noexcept
    {
        using Result = WinAppPacketResult;
        using End = WinAppPacketEnd;
        if (! complete || ! qpc100ns || timestampError) return {Result::ended, End::unavailable};
        if (qpc100ns > now100ns) return {Result::ended, End::timeout}; // existing terminal outcome
        const auto age = now100ns - qpc100ns;
        const bool late = age > ageLimit100ns;
        if (! late && age * 100u >= nowNs) return {Result::ended, End::unavailable};
        if (recoveryExpired (nowNs)) return {Result::ended, End::timeout};
        const bool gap = started && discontinuity;
        if (! late && ! gap) return {Result::accepted};
        if (! started || outsideRecovery (nowNs)) return {Result::ended, End::timeout};
        if (gap && ! noteGlitch (nowNs)) return {Result::ended, End::unavailable};
        recovering = true;
        return {Result::dropped};
    }

private:
    bool outsideRecovery (std::uint64_t nowNs) const noexcept
    {
        return nowNs < lastFreshNs || nowNs - lastFreshNs > recoveryLimitNs;
    }

    bool noteGlitch (std::uint64_t nowNs) noexcept
    {
        // The previous 20 events are kept in insertion order. A gap exactly
        // a second old is outside the half-open rolling window.
        if (count == recentGlitches.size()
            && nowNs - recentGlitches[next] < glitchWindowNs) return false;
        recentGlitches[next] = nowNs;
        next = (next + 1u) % recentGlitches.size();
        if (count < recentGlitches.size()) ++count;
        return true;
    }

    std::array<std::uint64_t, 20> recentGlitches {};
    std::size_t next {}, count {};
    std::uint64_t lastFreshNs {};
    bool started {}, recovering {};
};
} // namespace hypha::app_compare
