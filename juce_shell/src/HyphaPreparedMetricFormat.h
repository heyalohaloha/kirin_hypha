#pragma once
#include "PreparedFormat.h"
#include <atomic>
#include <cmath>
#include <cstdint>

namespace hypha::metric_needle
{
// Read under the processor's handleLock together with the calibration scope.
// An unsupported or held format withdraws demand, unlike lock contention.
struct PreparedMetricFormat
{
    std::uint32_t rate = 0, channels = 0;
    std::uint64_t generation = 0;
    juce::String scope;
    bool busy = true;
};
template <class Scope>
inline PreparedMetricFormat preparedMetricFormat (const juce::CriticalSection& lock,
    const kirin::PreparedFormat& format, const std::atomic<bool>& held, Scope readScope)
{
    const juce::ScopedTryLock guard (lock);
    if (! guard.isLocked()) return {};
    const auto hz = format.sampleRate;
    if (held.load() || ! format.generation || ! (hz >= 8000 && hz <= 384000) || hz != std::floor (hz))
        return { 0, 0, 0, readScope(), false };
    return { static_cast<std::uint32_t> (hz), static_cast<std::uint32_t> (format.channelRoles.size()),
             format.generation, readScope(), false };
}
}
