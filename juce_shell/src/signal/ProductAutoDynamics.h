#pragma once
// One plain answer for the DYNAMICS card: "the level does not matter here". It needs
// both same-run proofs, the eight settled static levels within 0.05 dB of each other
// and the accepted attack / release observation that the gain did not change.
#include "ProductSignalTypes.h"
#include "../HyphaDisplayNumber.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>
namespace hypha::signal_product::dynamics_answer
{
inline constexpr const char* sameState = "SAME AT MEASURED LEVELS";
struct Same { double spread {}; measure_face::PointId origin {}; };
inline std::optional<Same> sameAtEveryLevel (const measure_face::AutoSnapshot& view)
{
    if (! view.dynamicsGainUnchanged.valid() || view.dynamicsGainUnchanged.run != view.run) return {};
    std::vector<double> inputs, gains;
    measure_face::PointId origin;
    for (const auto& point : view.points)
    {
        const auto& plan = point.selection;
        if (plan.recipeCode != 12 || plan.origin.run != view.run) continue;
        if (! point.selectable() || ! plan.locked || plan.edited || ! point.trial || point.varying
            || ! point.measuredInput || ! std::isfinite (*point.measuredInput) || ! std::isfinite (point.delta)) return {};
        const auto nominal = plan.segments[plan.focus].peakDbfs;
        if (! std::isfinite (nominal) || std::find (inputs.begin(), inputs.end(), nominal) != inputs.end()) return {};
        inputs.push_back (nominal);
        gains.push_back (point.delta);
        origin = plan.origin;
    }
    if (gains.size() != 8) return {};
    const auto [low, high] = std::minmax_element (gains.begin(), gains.end());
    return *high - *low <= 0.05 ? std::optional<Same> (Same { *high - *low, origin }) : std::nullopt;
}
// Display copy only. The time response it replaces keeps its exact text among the details.
inline void answerCard (measure_face::AutoSnapshot& view)
{
    const auto same = sameAtEveryLevel (view);
    if (! same || view.rows.size() != 6) return;
    auto detail = view.rows[2];
    view.rows[2] = { "DYNAMICS", display_number::fixedAscii (same->spread, 2) + " dB", sameState, same->origin, {} };
    view.rows[2].measuredChannel = detail.measuredChannel;
    if (detail.reading.isEmpty()) return;
    detail.title = detail.reading.startsWith ("STEP ") ? "STEP" : detail.reading.startsWith ("BURST ") ? "BURST" : "DYNAMICS";
    view.rows.push_back (std::move (detail));
}
}
