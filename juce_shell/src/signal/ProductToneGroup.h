#pragma once
#include "../HyphaDisplayNumber.h"
#include "ProductSignalTypes.h"
#include "ProductSignalApi.h"
#include "ProductFloorText.h"
#include "ProductTemporalReasons.h"
namespace hypha::signal_product
{
inline juce::String toneLabel (const NativeResult& v)
{
    if (v.qualifier >= 6 && v.qualifier <= 8) return temporalReason (v.qualifier);
    if (v.kind == 31) return "NO QUALIFIED CONTROL";
    if (v.kind == 29) return "FLOOR " + hypha::display_number::fixedAscii (v.value, 2) + " dBFS";
    juce::String s (v.kind == 30 ? "THD+N " : "THD ");
    switch (v.qualifier)
    {
        case 1: s << hypha::display_number::fixedAscii (v.value, 2) << " dB"; break;
        case 2: s << hypha::display_number::fixedAscii (v.low, 2) << " ... " << hypha::display_number::fixedAscii (v.high, 2) << " dB"; break;
        case 5: case 9: s << hypha::display_number::fixedAscii (v.low, 2) << " ... " << hypha::display_number::fixedAscii (v.high, 2) << " dB"; break;
        case 3: s << floorText (limit_reading::toneBound (v.value, v.levels[0][0])); break;
        case 4: s << "OUT OF RANGE"; break;
        default: return "NO QUALIFIED CONTROL";
    }
    const auto top = v.levels[0][2];
    if (top > 0 && top <= 20000.) s << " 20 Hz - " << hypha::display_number::fixedAscii (top / 1000., 1) << " kHz";
    if (v.kind == 30 && std::isfinite (v.measuredInput))
        s << "  FLOOR " << hypha::display_number::fixedAscii (v.measuredInput, 2) << " dBFS";
    return s;
}

// The largest distortion the harmonic sweep, the two-tone and the folding items measured
// in this run. A tone at 1 kHz can be clean where a low or a high one is not.
struct LoudDistortion { const measure_face::ObservedPoint* point {}; juce::String reading; };
inline LoudDistortion loudestDistortion (const measure_face::AutoSnapshot& view)
{
    const measure_face::ObservedPoint* loud = nullptr;
    const auto level = [] (const measure_face::ObservedPoint& p) { return p.varying ? p.high : p.delta; };
    for (const auto& p : view.points)
    {
        const auto& plan = p.selection;
        if (plan.origin.run != view.run || ! p.trial || ! plan.locked || plan.edited || ! p.selectable()
            || (plan.recipeCode != 25 && (plan.recipeCode < 40 || plan.recipeCode > 42)) || view.lookup (plan.origin) != &p) continue;
        if (loud == nullptr || level (p) > level (*loud)) loud = &p;
    }
    if (loud == nullptr) return {};
    const auto text = [] (double v) { return hypha::display_number::fixedAscii (v, 2); };
    const auto code = loud->selection.recipeCode;
    if (code != 25)
        return { loud, juce::String (code == 40 ? "SMPTE " : code == 41 ? "TWIN " : "MAX FOLD ")
                     + (loud->varying ? text (loud->low) + " ... " + text (loud->high) : text (loud->delta)) + " dBc" };
    // The order and the tone of the harmonic peak are in its own rows.
    for (const auto& row : loud->spectrum)
        for (unsigned order = 0; order < 4; ++order)
            if (row[0] >= 0. && row[0] <= 15. && row[0] == std::floor (row[0]) && (static_cast<unsigned> (row[0]) & (1u << order)) != 0
                && row[2 + order] == loud->delta)
                return { loud, "H" + juce::String (int (order) + 2) + " " + text (loud->delta) + " dBc @ "
                             + hypha::display_number::fixedAscii (row[1], 1) + " Hz" };
    return { loud, text (loud->delta) + " dBc" };
}
// A qualified standalone THD experiment is not the same reading as the last
// gain-grid THD. Present one with its actual input level on the terminal copy.
inline void preferMeasuredToneCard (measure_face::AutoSnapshot& view)
{
    const measure_face::ObservedPoint* best = nullptr, * limit = nullptr;
    int bestRank = 0, limits = 0;
    bool ambiguous = false;
    for (const auto& p : view.points)
    {
        const auto& plan = p.selection;
        if (plan.origin.run != view.run || ! plan.origin.valid() || ! p.measured || ! p.trial
            || ! plan.locked || plan.edited || ! plan.usable() || plan.repeats != 3
            || (plan.recipeCode != 27 && plan.recipeCode != 28)) continue;
        // Below what this tone could resolve: the bound is known, the value is not.
        if (limit_reading::isBound (p.levelFocus) && ! p.varying && limit_reading::upperTenths (p.delta)
            && plan.segments[plan.focus].peakDbfs == (plan.recipeCode == 28 ? -6. : -18.))
        {
            if (limit == nullptr || (plan.recipeCode == 28 && limit->selection.recipeCode == 27)) { limit = &p; limits = 1; }
            else if (plan.recipeCode == limit->selection.recipeCode) ++limits;
        }
        if (! std::isfinite (p.low) || ! std::isfinite (p.high) || p.low > p.high) continue;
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
    auto& card = view.rows[3];
    if (best == nullptr && ! ambiguous)
        if (const auto loud = loudestDistortion (view); loud.point != nullptr)
        {
            if (card.origin == loud.point->selection.origin) return; // already on the card, in its own words
            card.trend.clear();
            card.origin = loud.point->selection.origin;
            card.reading = loud.reading;
            card.state = loud.point->varying ? "VARYING" : "";
            return;
        }
    // Nothing was measured above a floor and the card is empty. The THD bound of the
    // same run is still known; it never replaces a reading or another reason.
    if (best == nullptr && limits == 1 && card.reading.isEmpty()
        && (card.state == "BELOW PRE OR VARYING" || card.state == "BELOW FLOOR"))
    {
        card.trend.clear();
        card.origin = {};
        card.reading = "<= " + hypha::display_number::fixedAscii (*limit_reading::upperTenths (limit->delta), 1) + " dB";
        card.state = "THD " + hypha::display_number::fixedAscii (limit->selection.segments[limit->selection.focus].peakDbfs, 0) + " dBFS";
        return;
    }
    if (! best || ambiguous) return;
    card.trend.clear();
    card.reading = (best->varying ? hypha::display_number::fixedAscii (best->low, 2) + " ... " + hypha::display_number::fixedAscii (best->high, 2)
                                  : hypha::display_number::fixedAscii (best->delta, 2)) + " dB";
    card.origin = best->varying ? measure_face::PointId {} : best->selection.origin;
    card.state = "THD " + hypha::display_number::fixedAscii (best->selection.segments[best->selection.focus].peakDbfs, 0) + " dBFS";
}
}
