#pragma once
#include "ProductSignalTypes.h"
#include "ProductSignalApi.h"
namespace hypha::signal_product
{
inline juce::String toneLabel (const NativeResult& v)
{
    if (v.kind == 31) return "NO QUALIFIED CONTROL";
    if (v.kind == 29) return "FLOOR " + juce::String (v.value, 2) + " dBFS";
    juce::String s (v.kind == 30 ? "THD+N " : "THD ");
    switch (v.qualifier)
    {
        case 1: s << juce::String (v.value, 2) << " dB"; break;
        case 2: s << juce::String (v.low, 2) << " ... " << juce::String (v.high, 2) << " dB"; break;
        case 3: s << "BELOW FLOOR"; break;
        case 4: s << "OUT OF RANGE"; break;
        default: return "NO QUALIFIED CONTROL";
    }
    const auto top = v.levels[0][2];
    if (top > 0 && top <= 20000.) s << " 20 Hz - " << juce::String (top / 1000., 1) << " kHz";
    if (v.kind == 30 && std::isfinite (v.measuredInput))
        s << "  FLOOR " << juce::String (v.measuredInput, 2) << " dBFS";
    return s;
}

// A qualified standalone THD experiment is not the same reading as the last
// gain-grid THD. Present one with its actual input level on the terminal copy.
inline void preferMeasuredToneCard (measure_face::AutoSnapshot& view)
{
    const measure_face::ObservedPoint* best = nullptr;
    int bestRank = 0;
    bool ambiguous = false;
    for (const auto& p : view.points)
    {
        const auto& plan = p.selection;
        if (plan.origin.run != view.run || ! plan.origin.valid() || ! p.measured || ! p.trial
            || ! plan.locked || plan.edited || ! plan.usable() || plan.repeats != 3
            || (plan.recipeCode != 27 && plan.recipeCode != 28)
            || ! std::isfinite (p.low) || ! std::isfinite (p.high) || p.low > p.high) continue;
        const bool exact = p.levelFocus == 1 && ! p.varying && std::isfinite (p.delta)
            && p.low <= p.delta && p.delta <= p.high && view.lookup (plan.origin) == &p;
        const bool range = p.levelFocus == 2 && p.varying; // no point value is needed for a range
        if (! exact && ! range) continue;
        const auto input = plan.segments[plan.focus].peakDbfs;
        if (input != (plan.recipeCode == 28 ? -6. : -18.)) continue;
        const int rank = (exact ? 2 : 0) + (plan.recipeCode == 28 ? 2 : 1);
        if (rank == bestRank) ambiguous = true;
        if (rank > bestRank) { best = &p; bestRank = rank; ambiguous = false; }
    }
    if (! best || ambiguous) return;
    auto& card = view.rows[3];
    card.trend.clear();
    card.reading = (best->varying ? juce::String (best->low, 2) + " ... " + juce::String (best->high, 2)
                                  : juce::String (best->delta, 2)) + " dB";
    card.origin = best->varying ? measure_face::PointId {} : best->selection.origin;
    card.state = "THD " + juce::String (best->selection.segments[best->selection.focus].peakDbfs, 0) + " dBFS";
}
}
