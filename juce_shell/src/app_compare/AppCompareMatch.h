#pragma once

#include <algorithm>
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
};

enum class MatchStatus { waiting, insufficientHeadroom, ready };

struct MatchPlan
{
    MatchStatus status = MatchStatus::waiting;
    double targetDb = 0.0;
    double safeMaximumDb = 0.0;
    std::uint64_t measuredEpoch = 0;
};

inline constexpr unsigned matchWindowTicks = 100; // REF 10 s, 100 ms ticks
inline constexpr unsigned matchMinimumGatedBlocks = 30;
inline constexpr double monitorCeilingDbtp = -1.0;
inline constexpr double matchToleranceLu = 0.5;

inline MatchPlan planMatch (const MatchFacts& a, const MatchFacts& e, std::uint64_t epoch,
                            double monitorTrimDb = 0.0) noexcept
{
    const auto valid = [epoch] (const MatchFacts& f)
    {
        return epoch != 0 && f.epoch == epoch && f.windowTicks == matchWindowTicks
            && f.gatedBlocks >= matchMinimumGatedBlocks && f.gatedBlocks <= f.windowTicks
            && std::isfinite (f.lufs) && f.lufs >= -70.0 && f.lufs <= 24.0
            && std::isfinite (f.peakDbtp) && f.peakDbtp >= -100.0 && f.peakDbtp <= 24.0;
    };
    if (! valid (a) || ! valid (e) || ! std::isfinite (monitorTrimDb))
        return {};
    const auto safe = std::min (0.0, monitorCeilingDbtp - e.peakDbtp);
    const auto exact = a.lufs - e.lufs;
    const auto automatic = std::min (exact, safe);
    if (std::abs (automatic - exact) > matchToleranceLu)
        return { MatchStatus::insufficientHeadroom, 0.0, safe, epoch };
    // Physical A, recording and export never receive this trim. Its caller
    // may show a nonzero manual offset separately, not as automatic equality.
    return { MatchStatus::ready, std::min (safe, automatic + std::clamp (monitorTrimDb, -3.0, 3.0)), safe, epoch };
}

inline bool admissiblePlan (const MatchPlan& plan, std::uint64_t epoch) noexcept
{
    return epoch != 0 && plan.measuredEpoch == epoch && plan.status == MatchStatus::ready
        && std::isfinite (plan.targetDb) && std::isfinite (plan.safeMaximumDb)
        && plan.safeMaximumDb <= 0.0 && plan.targetDb <= plan.safeMaximumDb;
}

struct MatchSlew
{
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
        const double down = 120.0 / sampleRate, up = 12.0 / sampleRate;
        gainDb = std::min (plan.safeMaximumDb, gainDb + std::clamp (plan.targetDb - gainDb, -down, up));
        return true;
    }

    std::uint64_t epoch = 0;
    double gainDb = 0.0;
};
}
