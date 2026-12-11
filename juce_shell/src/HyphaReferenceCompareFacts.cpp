#include "HyphaReferenceCompareFacts.h"
#include "HyphaReferenceBlauertZones.h"
#include "HyphaReferenceComponent.h"
#include "HyphaReferenceCueSummary.h"
#include "reference_audition/ReferenceDynamicsRange.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <iterator>

namespace hypha::reference_ui
{
WatchCompareFacts watchCompareFacts (const State& state)
{
    WatchCompareFacts result;
    auto& out = result.values;
    out.fill (std::numeric_limits<double>::quiet_NaN());
    if (!state.separateComparisons || state.comparisonSlot != 2
        || state.cueSubstitute != CueSubstitute::none
        || (state.song.chosen && !state.song.shown))
        return result;
    const auto gain = chartGainDb (state);
    result.level = state.comparisonMode == "original" ? 2u
        : state.comparisonMode == "loudness_match" && std::isfinite (gain) ? 1u : 0u;
    if (result.level == 0) return result;
    result.scope = state.song.shown ? 2u : 1u;
    if (cueComparisonWindowReady (state) && std::isfinite (gain))
    {
        for (std::size_t band = 0; band < 4; ++band)
        {
            const auto a = state.aKirin->balanceDb[band], c = state.cueKirin->balanceDb[band];
            if (std::isfinite (a) && std::isfinite (c) && a > -200.0 && c > -200.0)
                out[1 + band] = a - c - gain;
        }
        if (state.song.shown)
            out[0] = static_cast<double> (state.song.aSlots) / 10.0;
        else
            out[0] = static_cast<double> (state.aKirin->frames) / 10.0;
        if (!state.song.shown && state.aKirin->medianDb.size() == state.aKirin->centersHz.size())
        {
            const auto contrast = blauertVersus (state.aKirin->centersHz, state.aKirin->medianDb,
                                                 state.cueKirin->centersHz, state.cueKirin->medianDb);
            out[35] = contrast.a;
            out[36] = contrast.other;
        }
    }
    if (state.song.shown) return result; // SONG has only balance.
    const auto timeline = state.visualTimeline;
    const auto measurement = state.cueMeasurement;
    if (timeline == nullptr || measurement == nullptr || measurement->audio.sampleRateHz <= 0)
        return result;
    const auto rate = static_cast<double> (measurement->audio.sampleRateHz);
    const auto frames = measurement->audio.totalSampleFrames;
    const auto seconds = static_cast<double> (frames) / rate;
    if (frames <= 0) return result;
    const auto start = std::isfinite (state.cueStartSeconds)
        ? std::llround (std::clamp (state.cueStartSeconds, 0.0, seconds) * rate) : 0;
    const auto end = std::isfinite (state.cueEndSeconds)
        ? std::llround (std::clamp (state.cueEndSeconds, 0.0, seconds) * rate) : frames;
    if (end <= start) return result;
    using namespace reference_audition;
    const auto c = kirinHops (*measurement, start, end);
    const auto ticks = timeline->aTicks;
    const auto window = std::clamp (timeline->binding.matchWindowBlocks, 30, DynamicsTicks::capacity);
    const auto used = ticks ? std::min (ticks->size(), static_cast<std::size_t> (window)) : 0u;
    const auto binsPerHop = c.hopSamples > 0
        ? std::max (1, static_cast<int> (std::llround (static_cast<double> (c.hopSamples) * 10.0 / rate))) : 1;
    const auto a = used >= 30 ? aggregateHops (ticks->data() + ticks->size() - used,
                                               used, binsPerHop, timeline->aTickChannels) : DynamicsHops {};
    if (a.size() != 0)
        out[0] = static_cast<double> (a.size()) * binsPerHop / 10.0;
    constexpr DynamicsFact metrics[] { DynamicsFact::crest, DynamicsFact::lufsS, DynamicsFact::width,
                                      DynamicsFact::correlation, DynamicsFact::attack };
    const auto copy = [&] (std::size_t index, const FactRange& range)
    {
        if (range.valid()) { out[index] = range.p10; out[index + 1] = range.median; out[index + 2] = range.p90; }
    };
    for (std::size_t i = 0; i < std::size (metrics); ++i)
    {
        copy (5 + i * 6, rangeOf (a[metrics[i]]));
        copy (8 + i * 6, rangeOf (c[metrics[i]]));
    }
    return result;
}
}
