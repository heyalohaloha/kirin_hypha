#include "HyphaReferenceCompareFacts.h"
#include "HyphaReferenceBlauertZones.h"
#include "HyphaReferenceComponent.h"
#include "HyphaReferenceCueSummary.h"
#include "reference_audition/ReferenceDynamicsRange.h"
#include "kirin_hypha_reference_board_ffi.h"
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
    const auto& binding = timeline->binding;
    // CUE facts use the exact original-sample receipt. An absent Cue must
    // never silently become the complete song or reuse the other selection.
    if (binding.hidden || binding.boardRole != KIRIN_REF_BOARD_ROLE_C || !binding.source
        || state.candidateId.isEmpty() || binding.candidateId != state.candidateId
        || state.cueId.isEmpty() || binding.cueId != state.cueId
        || binding.source->sourceFileSha256 != measurement->sourceFileSha256
        || binding.source->sourcePcmSha256 != measurement->sourcePcmSha256
        || binding.source->audio.sampleRateHz != measurement->audio.sampleRateHz
        || binding.source->audio.totalSampleFrames != measurement->audio.totalSampleFrames)
        return result;
    const auto rate = measurement->audio.sampleRateHz;
    const auto start = binding.sourceCueStartSample, end = binding.sourceCueEndSample;
    if (start < 0 || end <= start || end > measurement->audio.totalSampleFrames) return result;
    using namespace reference_audition;
    const auto c = kirinHops (*measurement, start, end);
    // A's observed bins are exactly 100 ms, never a rounded substitute for a source hop.
    if (rate % 10 != 0 || rate < 10 || c.hopSamples <= 0 || c.hopSamples % (rate / 10) != 0)
        return result;
    const auto bins = c.hopSamples / (rate / 10);
    if (bins > DynamicsTicks::capacity) return result;
    const auto binsPerHop = static_cast<int> (bins);
    const auto ticks = timeline->aTicks;
    const auto window = std::clamp (timeline->binding.matchWindowBlocks, 30, DynamicsTicks::capacity);
    const auto used = ticks ? std::min (ticks->size(), static_cast<std::size_t> (window)) : 0u;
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
    const auto sameHop = [&] (const auto& source) { return source && source->hopSamples == c.hopSamples; };
    const bool sameLoudnessHop = sameHop (measurement->loudness), sameStereoHop = sameHop (measurement->stereo);
    const bool exact[] { sameHop (measurement->dynamics), sameLoudnessHop, sameStereoHop, sameStereoHop,
        sameLoudnessHop && measurement->waveform && measurement->waveform->framesPerBin == c.hopSamples };
    for (std::size_t i = 0; i < std::size (metrics); ++i)
        if (exact[i])
        {
            copy (5 + i * 6, rangeOf (a[metrics[i]]));
            copy (8 + i * 6, rangeOf (c[metrics[i]]));
        }
    return result;
}
}
