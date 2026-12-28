#pragma once

#include "../HostAuxiliaryClock.h"

#include <cstdint>
#include <limits>

namespace hypha::live_compare
{
inline bool checkedClockAdd (std::int64_t a, std::int64_t b, std::int64_t& result) noexcept
{
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
    if ((b > 0 && a > maximum - b) || (b < 0 && a < minimum - b)) return false;
    result = a + b;
    return true;
}

inline bool checkedClockSubtract (std::int64_t a, std::int64_t b, std::int64_t& result) noexcept
{
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
    if ((b > 0 && a < minimum + b) || (b < 0 && a > maximum + b)) return false;
    result = a - b;
    return true;
}

// Which continuous clock a side uses as the ring index. VST3 continuous time and AU render time
// are NOT by themselves a shared origin or content/PDC proof. The AAX wrapper publishes the DAE
// AddClock counter; policy still requires an exact-host certificate and a documented delay bound.
enum class ClockBasis : std::uint8_t
{
    vst3Continuous,
    audioUnitRender,
    aaxEngine,
    pluginFrames,
    reaperProcessing // certified REAPER VST3 only; independent origins, never a host content clock
};
enum class ClockAuthority : std::uint8_t
{ none, certifiedContent, boundedAaxEngine, certifiedProject, logicRender, cubaseCycleContent };

constexpr bool certifiedVst3Analysis (ClockAuthority authority) noexcept
{
    return authority == ClockAuthority::certifiedContent || authority == ClockAuthority::certifiedProject;
}

constexpr ClockBasis clockBasisFor (AuxiliaryClockSource source) noexcept
{
    return source == AuxiliaryClockSource::vst3Continuous ? ClockBasis::vst3Continuous
         : source == AuxiliaryClockSource::audioUnitRender ? ClockBasis::audioUnitRender
         : source == AuxiliaryClockSource::aaxEngine ? ClockBasis::aaxEngine
         : ClockBasis::pluginFrames;
}

struct ContinuousReading
{
    std::int64_t samples = 0;
    bool valid = false;
    ClockBasis basis = ClockBasis::pluginFrames;
};

// Audio Thread. One per side; never shared between PRE and POST.
class ContinuousClock
{
public:
    ContinuousReading next (const HostAuxiliaryClock& auxiliary, std::int32_t frames,
                            bool certifiedReaper = false) noexcept
    {
        ContinuousReading reading;
        if (frames <= 0)
            return reading;
        reading.basis = clockBasisFor (auxiliary.source);
        if (certifiedReaper && auxiliary.source == AuxiliaryClockSource::vst3Continuous)
            reading.basis = ClockBasis::reaperProcessing;
        // Equal numbers must not carry K between unrelated clock origins. One invalid block
        // fences Publisher/Consumer's existing run/proof; normal reacquisition is unchanged.
        const bool changed = haveBasis && reading.basis != previousBasis;
        previousBasis = reading.basis;
        haveBasis = true;
        // An unnamed wrapper clock is not evidence of a continuous host clock.
        // Keep basis changes as a one-block fence; do not turn a local frame
        // accumulator into a correspondence clock for ordinary wrappers.
        if (reading.basis == ClockBasis::pluginFrames) return reading;
        if (reading.basis == ClockBasis::reaperProcessing)
        {
            reading.samples = pluginFrames;
            if (pluginFrames > std::numeric_limits<std::int64_t>::max() - frames) return reading;
            reading.valid = ! changed;
            pluginFrames += frames;
            return reading;
        }
        reading.samples = auxiliary.samples;
        reading.valid = auxiliary.valid && ! changed;
        return reading;
    }

private:
    std::int64_t pluginFrames = 0;
    ClockBasis previousBasis = ClockBasis::pluginFrames;
    bool haveBasis = false;
};

// Host-profile values for the callback gap. The initial values come from Studio Pro 8.1.2 and
// Pro Tools 2026.4 (regular callbacks, gaps of seconds); each host and buffer setting qualifies
// its own values before a profile ships.
struct GapProfile
{
    double factor = 2.5;          // a gap is longer than this many previous block durations
    double floorSeconds = 0.020;  // and never shorter than this
};

// Audio Thread. Reports whether the wall-clock time since the previous callback means the host
// skipped this side (plug-in sleep, stop), which invalidates any continuity across it.
class GapDetector
{
public:
    explicit GapDetector (GapProfile profileIn = {}) noexcept : profile (profileIn) {}

    bool observe (std::uint64_t nowNanos, std::int32_t frames, double sampleRate) noexcept
    {
        bool gap = false;
        if (havePrevious && previousFrames > 0 && sampleRate > 0.0 && nowNanos >= previousNanos)
        {
            const double expected = static_cast<double> (previousFrames) / sampleRate * 1.0e9;
            const double threshold = expected * profile.factor > profile.floorSeconds * 1.0e9
                                         ? expected * profile.factor
                                         : profile.floorSeconds * 1.0e9;
            gap = static_cast<double> (nowNanos - previousNanos) > threshold;
        }
        // A parameter flush is not a new audio deadline. In particular it
        // must not mask a stall between the two surrounding PCM callbacks.
        if (frames == 0) return gap;
        havePrevious = true;
        previousNanos = nowNanos;
        previousFrames = frames;
        return gap;
    }

    void reset() noexcept { havePrevious = false; }

private:
    GapProfile profile;
    bool havePrevious = false;
    std::uint64_t previousNanos = 0;
    std::int32_t previousFrames = 0;
};

// A delayed callback is not a missing audio interval when the host clock itself proves the next
// sample address. Project/loop continuity still fences seeks and edits in LoopTimeline.
inline bool callbackGapBreaksContinuity (bool wallGap, ClockBasis basis) noexcept
{
    return wallGap && basis == ClockBasis::pluginFrames;
}
}
