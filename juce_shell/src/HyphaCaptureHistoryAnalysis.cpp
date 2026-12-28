#include "HyphaCaptureHistoryPainter.h"

#include "HyphaTheme.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace hypha::capture_history
{
namespace
{
bool sameRun (const KirinMeterHistoryEntry& first,
              const KirinMeterHistoryEntry& second) noexcept
{
    // The span first: generation and run_id both restart at 1 for a new engine (D-12).
    return first.measurement_epoch == second.measurement_epoch
        && first.generation == second.generation && first.run_id == second.run_id;
}

bool adjacentExactObservations (const KirinMeterHistoryEntry& previous,
                                const KirinMeterHistoryEntry& current,
                                double sampleRate) noexcept
{
    if (previous.resolution != KIRIN_METER_HISTORY_10_HZ
        || current.resolution != KIRIN_METER_HISTORY_10_HZ
        || ! std::isfinite (sampleRate) || sampleRate < 1.0 || sampleRate > 1.0e9)
        return true; // No exact cadence can be inferred outside this contract.
    const auto step = std::max<std::uint64_t> (1, static_cast<std::uint64_t> (sampleRate / 10.0 + 0.5));
    return current.first_observed_frames >= previous.last_observed_frames
        && current.first_observed_frames - previous.last_observed_frames == step;
}

double secondsBeforeEnd (const std::vector<KirinMeterHistoryEntry>& history,
                         std::size_t index,
                         double sampleRate) noexcept
{
    if (history.empty() || index >= history.size() || ! std::isfinite (sampleRate)
        || sampleRate <= 0.0)
        return 0.0;
    const auto latest = history.back().last_observed_frames;
    const auto observed = history[index].last_observed_frames;
    return observed <= latest ? static_cast<double> (latest - observed) / sampleRate : 0.0;
}
}

void retainThrough (std::vector<KirinMeterHistoryEntry>& history,
                    std::uint64_t observedFrames)
{
    if (observedFrames == 0u)
    {
        history.clear();
        return;
    }
    history.erase (std::remove_if (history.begin(), history.end(), [observedFrames] (const auto& entry)
    {
        return entry.last_observed_frames > observedFrames;
    }), history.end());
}

TruePeakSummary analyseTruePeak (const std::vector<KirinMeterHistoryEntry>& history,
                                 double sampleRate)
{
    TruePeakSummary result;
    auto maximum = -std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < history.size(); ++index)
    {
        const auto value = history[index].true_peak.max;
        if (std::isfinite (value) && value > maximum)
        {
            maximum = value;
            result.available = true;
            result.windowMaximumDbtp = value;
            result.windowMaximumIndex = index;
        }
    }
    if (! result.available)
        return result;

    std::optional<std::size_t> excursionMaximum;
    const auto closeExcursion = [&]
    {
        if (excursionMaximum.has_value())
            result.eventIndices.push_back (*excursionMaximum);
        excursionMaximum.reset();
    };
    for (std::size_t index = 0; index < history.size(); ++index)
    {
        const auto value = history[index].true_peak.max;
        if (! std::isfinite (value) || ! hypha::tpOver (value))
        {
            closeExcursion();
            continue;
        }
        if (excursionMaximum.has_value()
            && (! sameRun (history[*excursionMaximum], history[index])
                || ! adjacentExactObservations (history[index - 1], history[index], sampleRate)))
            closeExcursion();
        if (! excursionMaximum.has_value()
            || value > history[*excursionMaximum].true_peak.max)
            excursionMaximum = index;
    }
    closeExcursion();
    std::sort (result.eventIndices.begin(), result.eventIndices.end());
    result.secondsBeforeEnd = secondsBeforeEnd (
        history, result.windowMaximumIndex, sampleRate);
    return result;
}
}
