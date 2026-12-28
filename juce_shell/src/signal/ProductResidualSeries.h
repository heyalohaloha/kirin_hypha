#pragma once
#include "../HyphaDisplayNumber.h"
#include "ProductMeasurementSeries.h"
#include "ProductTemporalReasons.h"
// SMPTE, twin tone and fold: one value, a range, or a reason, on screen and
// when a saved item is run again.
namespace hypha::signal_product::measured
{
// Product generator: each of the sixteen periods has 150 ms lead and 100 ms
// tail; only the unchanged 8192 samples determine its folded lines.
constexpr std::uint64_t foldBodyFrames (std::uint32_t rate) noexcept
{
    return 16ULL * (8192ULL + (3ULL * rate + 19ULL) / 20ULL + (rate + 9ULL) / 10ULL);
}
static_assert (foldBodyFrames (48000) == 323072ULL);
// Flatten the upper-order slots to actual output frequencies once, outside
// the callback. Neither the input level nor a mask is an output value.
inline bool collectResidual (ObservedPoint& point, const NativeResult& p)
{
    const auto code = point.selection.recipeCode;
    const auto fs = point.selection.sampleRate;
    const bool fold = code == 42;
    const auto count = fold ? 16u : (code == 40 ? 4u : 3u);
    if (code < 40 || code > 42 || p.kind != code || ! fs || p.qualifier != count || p.count != 3
        || ! p.receipt || p.receipt != point.trial || p.plan != point.selection.plan
        || point.selection.repeats != 3 || ! point.selection.usable()
        || point.selection.segments[point.selection.focus].frames != (fold ? foldBodyFrames (fs) : fs)) return false;
    point.spectrum.clear();
    for (unsigned i = 0; i < count; ++i)
    {
        const auto& r = p.curve[i];
        if (! std::isfinite (r[0]) || r[0] <= 0. || r[0] * 2. >= fs || (i && r[0] <= p.curve[i-1][0])
            || (r[1] != 0. && r[1] != 1.) || (r[1] && ! std::isfinite (r[2]))) return false;
        if (! fold)
        {
            constexpr double carrierBins[2][4] { { 6880., 6940., 7060., 7120. }, { 1000., 18000., 21000., 0. } };
            if (r[0] != carrierBins[code-40][i]) return false;
            point.spectrum.push_back (r);
            continue;
        }
        if (! std::isfinite (r[5]) || r[5] < 1. || r[5] > 3686. || std::floor (r[5]) != r[5]
            || r[0] != r[5] * fs / 8192.) return false;
        for (auto k : { 3, 4 })
            if (! std::isfinite (r[k]) || r[k] < 0. || r[k] > UINT32_MAX || r[k] != std::floor (r[k])) return false;
        const auto bin = static_cast<unsigned> (r[5]);
        std::array<unsigned,4097> occupied {};
        const auto project = [bin] (unsigned h)
        {
            const auto b = h * bin % 8192u;
            return std::min (b, 8192u - b);
        };
        for (unsigned h = 1; h <= 64; ++h) ++occupied[project (h)];
        for (unsigned h = 2; h <= 64; ++h)
        {
            const auto bit = h - 2;
            const auto k = project (h);
            const bool valid = (static_cast<std::uint32_t> (r[3 + bit / 32]) & (1u << (bit % 32))) != 0;
            if (h * bin <= 4096 || k == 0 || k == 4096 || occupied[k] != 1)
            {
                if (valid) return false;
                continue;
            }
            const auto db = p.folds[2*i + bit/32][bit%32];
            if (valid && ! std::isfinite (db)) return false;
            if (! std::isfinite (r[6]) || ! std::isfinite (r[7]) || r[7] < r[6]) return false;
            point.spectrum.push_back ({ k * (fs / 8192.), valid ? 1. : 0., db, r[0], r[1], r[2], r[6], r[7] });
        }
    }
    if (fold) std::sort (point.spectrum.begin(), point.spectrum.end(),
        [] (const auto& a, const auto& b) { return a[3] == b[3] ? a[0] < b[0] : a[3] < b[3]; });
    return ! point.spectrum.empty();
}

inline void residualSeries (const AutoSnapshot& src, SignalSnapshot& dst, const ObservedPoint& p)
{
    const auto code = p.selection.recipeCode;
    if (! p.selectable() || ! p.trial || code < 40 || code > 42 || p.selection.edited
        || ! p.selection.locked || p.selection.repeats != 3 || p.spectrum.empty()) return;
    const bool fold = code == 42;
    for (auto i = p.spectrum.begin(); i != p.spectrum.end();)
    {
        auto s = lineFor (p, src.revision, fold ? Metric::aliasDbc : Metric::imdDbc,
                          "dBc", fold ? "FOLD" : (code == 40 ? "SMPTE" : "TWIN"), "L");
        const auto input = (*i)[3];
        if (fold) s.row = input;
        while (i != p.spectrum.end() && (*i)[3] == input)
        {
            const auto& r = *i++;
            put (s, r[0], r[1] == 1. ? std::optional<double> (r[2]) : std::nullopt, "BELOW PRE OR VARYING");
        }
        if (s.matches (dst.selection)) dst.results.push_back (std::move (s));
    }
}

inline juce::String residualLabel (const NativeResult& p)
{
    const auto state = p.levels[0][0];
    if (state != 1. && state != 2.) return {};
    const auto title = juce::String (p.kind == 40 ? "SMPTE " : (p.kind == 41 ? "TWIN " : "MAX FOLD "));
    if (state == 2.) return title + hypha::display_number::fixedAscii (p.low, 2) + " ... " + hypha::display_number::fixedAscii (p.high, 2) + " dBc";
    return title + hypha::display_number::fixedAscii (p.value, 2) + " dBc";
}

inline void replayResidual (AutoSnapshot& src, SignalSnapshot& dst, const NativeResult& p,
                            const SignalSelection& plan, bool (*same) (const SignalSelection&, const SignalSelection&))
{
    dst.results.clear();
    src.stage = SessionStage::stopped;
    src.status = dst.status = "PARTIAL BELOW PRE OR VARYING";
    const auto* old = src.lookup (plan.origin);
    if (! old || old->trial == p.receipt || ! same (old->selection, plan) || ! same (dst.selection, plan)
        ) return;
    if (p.kind == 43) {
        src.status = dst.status = p.qualifier == 1 ? "The value moved during the take, so one number would mislead."
            : p.qualifier == 2 ? "Noise keeps this from settling on one value." : "PARTIAL BELOW PRE OR VARYING";
        return;
    }
    if (p.kind != plan.recipeCode) return;
    ObservedPoint fresh { plan, p.value, p.low, p.high, true, true, false, false };
    fresh.trial = p.receipt;
    fresh.varying = p.levels[0][0] == 2.;
    if (p.levels[0][0] == 0.) fresh.coherent = false;
    if (! collectResidual (fresh, p)) return;
    residualSeries (src, dst, fresh);
    src.stage = SessionStage::complete;
    src.status = dst.status = residualLabel (p); if(p.levels[0][0]==2. && p.levels[0][1]!=0.) dst.status = src.status += juce::String (" / ") + (p.levels[0][1]==9.?distortionNoiseRangeReason():temporalReason(p.levels[0][1]==1.?6u:5u));
    if (p.levels[0][0] == 0.) {
        const auto reason = p.levels[0][1];
        src.status = dst.status = reason == 1. ? "BELOW FLOOR" : reason == 2. ? "Noise keeps this from settling on one value." : "NOT MEASURED";
    }
}
}
