#pragma once

#include <algorithm>
#include <array>
#include <limits>
#include <cmath>
#include <cstdint>

namespace hypha::app_compare
{
// Measurement worker input. Both sides use the existing REF K-weighted/gated
// LUFS and true peak estimator over identical window lengths. Do not feed
// capture-provided levels, sample peaks or RF/DAW-alignment guesses here.
struct MatchFacts
{
    double lufs;
    double peakDbtp;
    unsigned windowTicks;
    unsigned gatedBlocks;
    std::uint64_t epoch; // common comparison epoch set by the host
    unsigned sourceRate = 0; // actual REF capture rate, not a new displayed metric
};

enum class MatchStatus { waiting, insufficientHeadroom, ready };

struct MatchPlan
{
    MatchStatus status = MatchStatus::waiting;
    double targetDb = 0.0;
    double safeMaximumDb = 0.0;
    std::uint64_t measuredEpoch = 0;
    double referenceLufs = std::numeric_limits<double>::quiet_NaN();
    MatchFacts reference {}, source {};
    double trimDb = 0.0;
    double shortfallDb() const noexcept
    {
        // Preserve the 0.5 LU admission tolerance, but do not erase a
        // measured ceiling deficit. Manual trim is a separate user offset.
        return status != MatchStatus::waiting
            ? std::max (0.0, referenceLufs - source.lufs - safeMaximumDb) : 0.0;
    }
};

inline constexpr unsigned matchWindowTicks = 100; // REF 10 s, 100 ms ticks: the least a match is made from
inline constexpr unsigned matchLongestTicks = 6000; // 10 min: what a standing match goes on listening to
inline constexpr unsigned matchMinimumGatedBlocks = 30;
inline constexpr double monitorCeilingDbtp = -1.0;
inline constexpr double matchToleranceLu = 0.5;
// Approved reserve from independent sample-state old-filter audit, up to 20 kHz.
// Above-band stress is a documented limitation; only positive boost uses it.
inline double boostReserveDb(unsigned rate) noexcept
{
    switch(rate){case 44100:return .64;case 48000:return .64;case 96000:return .93;default:return 0.;}
}

inline MatchPlan planMatch (const MatchFacts& a, const MatchFacts& e, std::uint64_t epoch,
                            double monitorTrimDb = 0.0) noexcept
{
    const auto valid = [epoch] (const MatchFacts& f)
    {
        return epoch != 0 && f.epoch == epoch && f.windowTicks >= matchWindowTicks && f.windowTicks <= matchLongestTicks
            && f.gatedBlocks >= matchMinimumGatedBlocks && f.gatedBlocks <= f.windowTicks
            && std::isfinite (f.lufs) && f.lufs >= -70.0 && f.lufs <= 24.0
            && std::isfinite (f.peakDbtp) && f.peakDbtp >= -100.0 && f.peakDbtp <= 24.0;
    };
    if (! valid (a) || ! valid (e) || ! std::isfinite (monitorTrimDb))
        return {};
    auto safe = monitorCeilingDbtp - e.peakDbtp;
    if (safe > 0.) safe = std::max(0.,safe - boostReserveDb(e.sourceRate));
    const auto exact = a.lufs - e.lufs;
    const auto automatic = std::min (exact, safe);
    if (std::abs (automatic - exact) > matchToleranceLu)
        return { MatchStatus::insufficientHeadroom, safe, safe, epoch, a.lufs, a, e, monitorTrimDb };
    // Physical A, recording and export never receive this trim. Its caller
    // may show a nonzero manual offset separately, not as automatic equality.
    return { MatchStatus::ready, std::min (safe, automatic + std::clamp (monitorTrimDb, -3.0, 3.0)),
             safe, epoch, a.lufs, a, e, monitorTrimDb };
}

inline bool admissiblePlan (const MatchPlan& plan, std::uint64_t epoch) noexcept
{
    // Do not admit positive gain merely because a caller supplied a matching
    // maximum. Re-derive both numbers from the measured facts of this epoch.
    if (plan.measuredEpoch != epoch || plan.status == MatchStatus::waiting) return false;
    const auto checked = planMatch (plan.reference, plan.source, epoch, plan.trimDb);
    return checked.status == plan.status && checked.referenceLufs == plan.referenceLufs
        && checked.targetDb == plan.targetDb && checked.safeMaximumDb == plan.safeMaximumDb
        && plan.targetDb <= plan.safeMaximumDb;
}

struct MatchSlew
{
    static constexpr double downPerSecond = 120.0, upPerSecond = 12.0;
    void clear() noexcept { epoch = 0; gainDb = 0.0; }

    // One call per rendered E frame. Prime while E is inaudible; the owning
    // monitor also crossfades A/E when admitting or retiring E.
    bool prepare (const MatchPlan& plan, std::uint64_t nextEpoch) noexcept
    {
        if (! admissiblePlan (plan, nextEpoch))
        {
            clear();
            return false;
        }
        epoch = nextEpoch;
        gainDb = plan.targetDb;
        return true;
    }

    bool advance (const MatchPlan& plan, std::uint64_t currentEpoch, unsigned sampleRate) noexcept
    {
        if (epoch != currentEpoch || sampleRate == 0 || ! admissiblePlan (plan, currentEpoch)
            || ! std::isfinite (gainDb) || gainDb > plan.safeMaximumDb)
        {
            clear();
            return false; // A until a new admission explicitly primes E
        }
        const double down = downPerSecond / sampleRate, up = upPerSecond / sampleRate;
        gainDb = std::min (plan.safeMaximumDb, gainDb + std::clamp (plan.targetDb - gainDb, -down, up));
        return true;
    }

    std::uint64_t epoch = 0;
    double gainDb = 0.0;
};

// Display-only true-peak loss, using the same K-weighted frame energies.
// The shadow gain follows the existing loudness guard but never the peak
// rescue. A and the render envelope are neither read back nor changed here.
template<int maxFrames>
class AppPeakLoss final
{
    struct Energy { double withoutPeak {}, withPeak {}; unsigned frames {}; };
    static constexpr double lossThreshold = 0.8912509381337456; // 0.5 dB power ratio
    // On the three supported rates a block spans at most this many 10 ms bins.
    std::array<Energy, maxFrames / 441 + 2> segments {};
    std::array<Energy, 300> window {};
    Energy partial {};
    unsigned tick {}, elapsed {}, segment {}, filled {}, index {};
    double shadow = 1;
    float power = 1;
public:
    void configure (unsigned rate) noexcept
    {
        tick = rate == 44100 || rate == 48000 || rate == 96000 ? rate / 100 : 0;
        reset();
    }
    void reset() noexcept
    {
        window = {};
        partial = {};
        elapsed = segment = filled = index = 0;
        shadow = power = 1;
    }
    void frame (double weight, double applied, double desired, double down, double up, bool follow) noexcept
    {
        if (! tick) return;
        if (follow) shadow = std::clamp (desired, shadow * down, shadow * up);
        auto& bin = segments[segment];
        if (! bin.frames) bin = {};
        bin.withoutPeak += weight * shadow * shadow;
        bin.withPeak += weight * applied * applied;
        ++bin.frames;
        if (++elapsed == tick) { ++segment; elapsed = 0; }
    }
    void endBlock (double peakScale) noexcept
    {
        bool updates = false;
        for (auto& bin : segments)
        {
            if (! bin.frames) continue;
            partial.withoutPeak += bin.withoutPeak;
            partial.withPeak += bin.withPeak * (peakScale * peakScale);
            partial.frames += bin.frames;
            bin.frames = 0;
            if (partial.frames != tick) continue;
            window[index] = partial;
            index = (index + 1) % window.size();
            filled = std::min (filled + 1, static_cast<unsigned> (window.size()));
            partial = {};
            updates = true;
        }
        segment = 0;
        if (! updates || filled != window.size()) return;
        double noPeak = 0, withPeak = 0;
        unsigned limitedBins = 0;
        for (const auto& bin : window)
        {
            noPeak += bin.withoutPeak;
            withPeak += bin.withPeak;
            limitedBins += bin.withPeak < lossThreshold * bin.withoutPeak;
        }
        // Avoid presenting an isolated transient as a sustained deficit;
        // at least 300 ms of limited signal must contribute to the 3 s window.
        power = limitedBins >= 30 && noPeak > 0 && withPeak < lossThreshold * noPeak
            ? static_cast<float> (std::max (withPeak / noPeak, 1e-12)) : 1.f;
    }
    float powerRatio() const noexcept { return power; }
    bool valid() const noexcept { return tick != 0 && filled == window.size(); }
};
}

#include "AppCompareMonitor.h"
