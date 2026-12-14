#pragma once
#include "ProductSignalTypes.h"
#include "ProductSignalApi.h"

namespace hypha::signal_product::spectral
{
using Row = std::array<double, 11>;
using Data = measure_face::ObservedPoint;
inline bool has (const Row& x, unsigned mask)
{
    const auto bits = x[0];
    return std::isfinite (bits) && bits >= 0 && bits < 64 && std::trunc (bits) == bits
        && (static_cast<unsigned> (bits) & mask) == mask;
}
inline bool neighbours (const Data& a, const Data& b)
{
    const auto& x = a.selection;
    const auto& y = b.selection;
    if (! x.usable() || ! y.usable() || ! x.origin.valid() || ! y.origin.valid()
        || x.recipeCode != 23 || y.recipeCode != 13 || x.edited || y.edited || ! x.locked || ! y.locked
        || ! a.measured || ! b.measured || ! a.trial || ! b.trial || a.trial == b.trial
        || a.spectrum.size() != 32 || b.spectrum.size() != 32) return false;
    return x.origin.run == y.origin.run && x.origin.ordinal + 1 == y.origin.ordinal
        && x.plan == y.plan && x.buffer == y.buffer && x.sampleRate == y.sampleRate
        && x.host == y.host && x.format == y.format && x.repeats == 3 && y.repeats == 3
        && x.segments[x.focus].seed == y.segments[y.focus].seed
        && x.segments[x.focus].frames == 131072 && y.segments[y.focus].frames == 4ULL * x.sampleRate;
}
inline bool stable (const Row& a, const Row& b, double hzPerBin)
{
    return has (a, 3) && has (b, 17) && std::isfinite (a[1]) && a[1] > 0
        && std::isfinite (b[1]) && std::abs (a[1] - b[1]) <= hzPerBin * 0.500001
        && b[2] >= 0.9 && b[2] <= 1.0 && std::isfinite (a[3]) && std::isfinite (a[4]);
}
// The two measurements must be successive cells of a single sealed session.
// Weak coherence disables a bin, not good neighbours, and never invents 0.
inline void qualify (measure_face::AutoSnapshot& out)
{
    if (out.points.size() < 2 || out.rows.size() != 6) return;
    auto& sweep = out.points[out.points.size() - 2];
    const auto& pink = out.points.back();
    if (! neighbours (sweep, pink)) return;
    std::size_t n = 0;
    for (std::size_t i = 0; i < 31; ++i)
        if (stable (sweep.spectrum[i], pink.spectrum[i], sweep.selection.sampleRate / 131072.)) ++n;
    sweep.coherent = n > 0;
    if (sweep.coherent)
    {
        out.rows[1].origin = sweep.selection.origin;
        out.rows[0].origin = sweep.selection.origin;
    }
    else { out.rows[1].origin = {}; out.rows[0].origin = {}; }
    if (n < 31 && out.rows[1].state.isEmpty()) out.rows[1].state = "PARTIAL";
}
// Pink owns H1; the sweep can use gamma as a quality mask, never as
// permission to stamp a Pink result with a different receipt.
inline void pinkSeries (const measure_face::AutoSnapshot& source, measure_face::SignalSnapshot& signal, const Data& pink)
{
    using namespace measure_face;
    const auto& plan = signal.selection;
    if (! pink.selectable() || pink.selection.recipeCode != 13 || plan.recipeCode != 13
        || ! plan.locked || plan.edited || ! pink.trial || pink.spectrum.size() != 32
        || plan.origin.run != source.run || ! (plan.origin == pink.selection.origin)
        || plan.plan != pink.selection.plan || plan.repeats != 3 || ! plan.usable()
        || plan.segments[plan.focus].wave != Wave::pink
        || plan.segments[plan.focus].frames != 4ULL * plan.sampleRate) return;
    ResultSeries line;
    line.origin = plan.origin; line.plan = plan.plan;
    line.trial = pink.trial; line.revision = source.revision;
    line.metric = Metric::responseDb; line.unit = "dB";
    line.reference = "H1"; line.band = plan.segments[plan.focus].channel;
    for (std::size_t i = 0; i < 31; ++i)
    {
        const auto& z = pink.spectrum[i];
        if (! has (z, 1) || ! std::isfinite (z[1]) || z[1] <= 0
            || (! line.bins.empty() && z[1] <= line.bins.back().x)) return;
        SampleBin bin;
        bin.x = z[1];
        bin.coherent = has (z, 48) && z[2] >= 0.9 && z[2] <= 1. && std::isfinite (z[9])
            && z[1] <= plan.sampleRate / 2.;
        if (bin.coherent)
        {
            bin.post = z[9];
            if (! line.qualified) line.focus = line.bins.size();
            line.qualified = true;
        }
        else if (has (z, 16) && z[2] >= 0. && z[2] < 0.9)
            bin.missingReason = juce::String::fromUTF8 (u8"LOW COHERENCE  γ² ") + juce::String (z[2], 3);
        else bin.missingReason = "NO QUALIFIED RESPONSE";
        line.bins.push_back (std::move (bin));
    }
    if (line.matches (plan)) signal.results.push_back (std::move (line));
}
inline void expose (const measure_face::AutoSnapshot& source, measure_face::SignalSnapshot& signal,
                    const Data& a)
{
    using namespace measure_face;
    const auto& plan = signal.selection;
    const Data* b = nullptr;
    for (const auto& p : source.points)
        if (neighbours (a, p)) { if (b) return; b = &p; }
    if (! b) return;
    const auto append = [&] (Metric metric, const char* unit, std::size_t column, bool timeDomain)
    {
        ResultSeries line;
        line.origin = plan.origin;
        line.plan = plan.plan;
        line.trial = a.trial;
        line.revision = source.revision;
        line.metric = metric;
        line.unit = unit;
        line.reference = column == 8 ? "RAW" : (column == 2 ? "ENVELOPE" : juce::String::fromUTF8 (u8"ALIGNED τ"));
        line.band = plan.segments[plan.focus].channel;
        for (std::size_t i = 0; i < (timeDomain ? 32u : 31u); ++i)
        {
            const auto& s = a.spectrum[i];
            const auto& z = b->spectrum[i];
            SampleBin bin;
            if (timeDomain)
            {
                if (! has (s, 4)) break;
                bin.x = s[5];
                bin.coherent = (metric != Metric::decay || has (s, 8)) && std::isfinite (s[column]);
                if (column == 2) bin.coherent = bin.coherent && has (s, 16) && s[2] >= 0.;
                if (! bin.coherent) bin.missingReason = "BELOW FLOOR";
            }
            else
            {
                if (! has (z, 1)) return;
                bin.x = has (s, 1) ? s[1] : z[1];
                bin.coherent = stable (s, z, plan.sampleRate / 131072.);
                if (! bin.coherent)
                {
                    bin.missingReason = "NO QUALIFIED RESPONSE";
                    if (has (z, 16) && z[2] >= 0. && z[2] < 0.9)
                        bin.missingReason = juce::String::fromUTF8 (u8"LOW COHERENCE  γ² ") + juce::String (z[2], 3);
                }
            }
            if (! std::isfinite (bin.x) || (! line.bins.empty() && bin.x <= line.bins.back().x)) return;
            if (bin.coherent)
            {
                bin.post = s[column];
                if (! line.qualified) line.focus = line.bins.size();
                line.qualified = true;
            }
            line.bins.push_back (std::move (bin));
        }
        if (line.matches (plan)) signal.results.push_back (std::move (line));
    };
    append (Metric::phaseRad, "rad", 3, false);
    append (Metric::delayMs, "ms", 4, false);
    append (Metric::impulse, "FS", 6, true);
    append (Metric::impulse, "FS", 2, true);
    append (Metric::phaseRad, "rad", 8, false);
    append (Metric::responseDb, "dB", 7, false);
    append (Metric::decay, "dB", 10, true);
}

inline juce::String order (const NativeResult& p)
{
    if (p.qualifier < 2 || p.qualifier > 5 || ! std::isfinite (p.measuredInput)
        || p.measuredInput <= 0. || ! std::isfinite (p.value)) return "NO RESOLVED ORDER";
    return "H" + juce::String (static_cast<int> (p.qualifier)) + " " + juce::String (p.value, 2)
        + " dBc @ " + juce::String (p.measuredInput, 1) + " Hz";
}
}
