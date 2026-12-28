#pragma once
#include "../HyphaDisplayNumber.h"
#include "ProductSignalTypes.h"
#include "ProductSignalApi.h"
#include "ProductAddedPointsApi.h"

namespace hypha::signal_product::spectral
{
using Row = std::array<double, 11>;
using Data = measure_face::ObservedPoint;
inline bool has (const Row& x, unsigned mask)
{
    const auto bits = x[0];
    // 64 and 128 mark a response the take ended too early to settle (Rust sets them).
    return std::isfinite (bits) && bits >= 0 && bits < 256 && std::trunc (bits) == bits
        && (static_cast<unsigned> (bits) & mask) == mask;
}
// A sweep can carry 33 pairs of extra rows after the ordinary 32.
// Reject a malformed adjunct without discarding the verified sweep.
inline void unpackBands (Data& sweep, const NativeResult& p)
{
    const auto& plan = sweep.selection;
    if (p.kind != 23 || plan.recipeCode != 23 || sweep.spectrum.size() != 32
        || ! p.receipt || p.receipt != sweep.trial || p.plan != plan.plan
        || p.session != plan.origin.run || p.ordinal != plan.origin.ordinal) return;
    auto at = [&] (unsigned i) { return static_cast<double> (p.folds[i/32][i%32]); };
    if (! (at (0) >= 1 && at (0) <= 33 && at (1) >= 3 && at (1) <= 16 && at (2) == 512)
        || std::floor (at (0)) != at (0) || std::floor (at (1)) != at (1)) return;
    const auto n = static_cast<unsigned> (at (1));
    std::vector<Row> extra;
    double last = 0.;
    for (unsigned i = 0; i < static_cast<unsigned> (at (0)); ++i)
    {
        const auto offset = 3 + i * 18;
        const auto hz = at (offset), bits = at (offset+1);
        if (! (hz > last && hz >= 48. && hz <= 10000. && hz < plan.sampleRate * 0.5)
            || ! (bits >= 3. && bits < (1u << n)) || std::floor (bits) != bits) return;
        const auto mask = static_cast<unsigned> (bits);
        if (! (mask & 1u)) return;
        Row first { hz, static_cast<double> (n), bits }, next {};
        double previous = 0.;
        for (unsigned j = 0; j < n; ++j)
        {
            if (! (mask & (1u << j))) continue;
            const auto db = at (offset+2+j);
            if (! std::isfinite (db) || db > previous || (! j && db != 0.)) return;
            previous = db;
            (j < 8 ? first[j+3] : next[j-8]) = db;
        }
        last = hz;
        extra.push_back (first);
        extra.push_back (next);
    }
    sweep.spectrum.insert (sweep.spectrum.end(), extra.begin(), extra.end());
}
inline bool neighbours (const Data& a, const Data& b)
{
    const auto& x = a.selection;
    const auto& y = b.selection;
    if (! x.usable() || ! y.usable() || ! x.origin.valid() || ! y.origin.valid()
        || x.recipeCode != 23 || y.recipeCode != 13 || x.edited || y.edited || ! x.locked || ! y.locked
        || ! a.measured || ! b.measured || ! a.trial || ! b.trial || a.trial == b.trial
        || a.spectrum.size() < 32 || a.spectrum.size() > 98 || a.spectrum.size() % 2 || b.spectrum.size() != 32) return false;
    return x.origin.run == y.origin.run && x.origin.ordinal + 1 == y.origin.ordinal
        && x.plan == y.plan && x.buffer == y.buffer && x.sampleRate == y.sampleRate
        && x.host == y.host && x.format == y.format && x.repeats == 3 && y.repeats == 3
        && x.segments[x.focus].seed == y.segments[y.focus].seed
        && x.segments[x.focus].frames == 131072 && y.segments[y.focus].frames == 4ULL * x.sampleRate;
}
inline bool pinkRange (const Row& z) { return ! has (z,32) && std::isfinite (z[7]) && std::isfinite (z[8]) && z[8] > z[7]; }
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
// Selection is tied to the first actual H1 value, not the minimum
// coherence of the whole run. Keep the run-level warning separate.
inline bool h1Bin (const Row& z, double rate)
{
    return has (z, 33) && std::isfinite (z[9])
        && z[1] > 0. && z[1] <= std::min (20000., std::floor (rate * 45. / 100.));
}
inline bool hasH1 (const Data& pink)
{
    const auto& plan = pink.selection;
    if (! plan.usable() || plan.recipeCode != 13 || plan.repeats != 3
        || ! plan.locked || plan.edited || ! pink.measured || ! pink.trial
        || ! (pink.delta >= 0. && pink.delta <= 1.) || pink.spectrum.size() != 32
        || plan.segments[plan.focus].wave != measure_face::Wave::pink
        || plan.segments[plan.focus].frames != 4ULL * plan.sampleRate) return false;
    double previous = 0.;
    bool actual = false;
    for (std::size_t i = 0; i < 31; ++i)
    {
        const auto& z = pink.spectrum[i];
        if (! has (z, 1) || ! std::isfinite (z[1]) || z[1] <= previous) return false;
        if (has (z, 16) && ! (z[2] >= pink.delta && z[2] <= 1.)) return false;
        previous = z[1];
        actual |= h1Bin (z, plan.sampleRate) || pinkRange(z) || (z[6] == 1. || z[6] == 2.);
    }
    return actual;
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
        bin.coherent = h1Bin (z, plan.sampleRate);
        if (bin.coherent)
        {
            bin.post = z[9];
            if (! line.qualified) line.focus = line.bins.size();
            line.qualified = true;
        }
        else if (pinkRange(z)) {
            bin.low=z[7]; bin.high=z[8]; bin.missingReason="VARYING";
            if (! line.qualified) line.focus=line.bins.size(); line.qualified=true;
        }
        else if (z[6] == 1. || z[6] == 2.) {
            bin.missingReason=z[6]==2. ? "This frequency cannot be resolved with noise. See the sweep result." : "Noise keeps this from settling on one value.";
            if (! line.qualified) line.focus=line.bins.size(); line.qualified=true; // report reason, not point value
        }
        else if (z[1] > std::min (20000., std::floor (plan.sampleRate * 45. / 100.)))
            bin.missingReason = "OUTSIDE PINK RANGE";
        else if (has (z, 16) && z[2] >= 0. && z[2] < 0.9)
            bin.missingReason = juce::String::fromUTF8 (u8"LOW COHERENCE  γ² ") + hypha::display_number::fixedAscii (z[2], 3);
        else bin.missingReason = "NO QUALIFIED RESPONSE";
        line.bins.push_back (std::move (bin));
    }
    if (line.matches (plan)) signal.results.push_back (std::move (line));
}
// The added frequencies, merged into a line in frequency order. The 31 bins are
// not touched. Below the pink range each takes the pink's coherence at its own
// frequency; above it there is no pink to ask.
inline void mergeAdded (measure_face::ResultSeries& line, const Data& sweep, const Data& pink,
                        std::size_t column, std::uint32_t rate)
{
    const auto pinkTop = std::min (20000., std::floor (rate * 45. / 100.));
    for (const auto& s : sweep.added)
    {
        if (! has (s, 1) || ! std::isfinite (s[1]) || s[1] <= 0.) return;
        const Row* witness = nullptr;
        for (const auto& z : pink.added)
            if (z[1] == s[1] && has (z, 1)) witness = &z;
        const bool covered = s[1] > pinkTop
            || (witness && has (*witness, 17) && (*witness)[2] >= 0.9 && (*witness)[2] <= 1.);
        const bool noDelay = line.metric == measure_face::Metric::delayMs && has (s, 128u);
        measure_face::SampleBin bin;
        bin.x = s[1]; bin.added = true;
        bin.coherent = has (s, 3) && covered && ! noDelay && std::isfinite (s[column]);
        if (bin.coherent) bin.post = s[column];
        else if (has (s, 64u)) bin.missingReason = "The sweep ended before this frequency settled.";
        else if (noDelay) bin.missingReason = "The three takes do not agree on one group delay.";
        else if (witness && has (*witness, 16) && (*witness)[2] >= 0. && (*witness)[2] < 0.9)
            bin.missingReason = juce::String::fromUTF8 (u8"LOW COHERENCE  γ² ") + hypha::display_number::fixedAscii ((*witness)[2], 3);
        else bin.missingReason = "NO QUALIFIED RESPONSE";
        const auto at = std::lower_bound (line.bins.begin(), line.bins.end(), bin.x,
                                          [] (const measure_face::SampleBin& b, double hz) { return b.x < hz; });
        if (at != line.bins.end() && at->x == bin.x) continue;
        const auto index = static_cast<std::size_t> (at - line.bins.begin());
        if (line.qualified && index <= line.focus) ++line.focus;
        else if (! line.qualified && bin.coherent) { line.focus = index; line.qualified = true; }
        line.bins.insert (at, std::move (bin));
    }
}
// The added points join the sweep they were read with.
inline void attachAdded (measure_face::AutoSnapshot& out, std::unique_ptr<NativeAddedPoints> read)
{
    if (! read || read->version != 1 || read->bytes != sizeof (NativeAddedPoints) || read->count != read->rows.size()) return;
    for (auto& point : out.points)
        if (point.trial == read->receipt && point.selection.plan == read->plan
            && (point.selection.recipeCode == 23 || point.selection.recipeCode == 13))
            point.added.assign (read->rows.begin(), read->rows.end());
}
// Only the 32nd time row of a sealed sweep owns this optional pair.
// It is never a response frequency, level or extrapolated RT60.
inline void impulseEvidence (juce::String& label, const Row& last)
{
    if (label.isEmpty() || ! has (last, 36) || has (last, 1) || has (last, 2)
        || ! (last[1] == -1. || (last[1] >= 0. && last[1] <= 1.))) return;
    label << "   PRE-RING ";
    if (last[1] < 0.) label << juce::String::fromUTF8 (u8"—");
    else if (last[1] > 0. && last[1] < 0.0001) label << "<0.01%";
    else label << hypha::display_number::fixedAscii (100. * last[1], 2) << "%";
    label << juce::String::fromUTF8 (u8"   TO −60 dB ");
    if (last[3] == 1. && std::isfinite (last[4]) && last[4] > 0.)
    {
        if (last[4] < 0.001) label << "<0.001";
        else label << hypha::display_number::fixedAscii (last[4], 3);
        label << " ms";
    }
    else label << juce::String::fromUTF8 (u8"—");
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
        if (metric == Metric::impulse && timeDomain && plan.recipeCode == 23)
            impulseEvidence (line.band, a.spectrum[31]);
        for (std::size_t i = 0; i < (timeDomain ? 32u : 31u); ++i)
        {
            const auto& s = a.spectrum[i];
            const auto& z = b->spectrum[i];
            SampleBin bin;
            if (timeDomain)
            {
                if (! has (s, 4)) break;
                bin.x = s[5];
                if (metric == Metric::decay)
                {
                    if (i < 16) continue;
                    if (! has (a.spectrum[16], 12)) return;
                    bin.x -= a.spectrum[16][5];
                    line.reference = "OBSERVED";
                    line.band = "FULL BAND";
                }
                bin.coherent = (metric != Metric::decay || has (s, 8)) && std::isfinite (s[column]);
                if (column == 2) bin.coherent = bin.coherent && has (s, 16) && s[2] >= 0.;
                if (! bin.coherent) bin.missingReason = "BELOW FLOOR";
            }
            else
            {
                if (! has (z, 1)) return;
                bin.x = has (s, 1) ? s[1] : z[1];
                const bool noDelay = metric == Metric::delayMs && has (s, 128u);
                bin.coherent = stable (s, z, plan.sampleRate / 131072.) && ! noDelay;
                if (! bin.coherent)
                {
                    bin.missingReason = has(s,64u)?"The sweep ended before this frequency settled."
                        : noDelay ? "The three takes do not agree on one group delay." : "NO QUALIFIED RESPONSE";
                    if (!has(s,64u)&&has (z, 16) && z[2] >= 0. && z[2] < 0.9)
                        bin.missingReason = juce::String::fromUTF8 (u8"LOW COHERENCE  γ² ") + hypha::display_number::fixedAscii (z[2], 3);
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
        if (! timeDomain) mergeAdded (line, a, *b, column, plan.sampleRate);
        if (line.matches (plan)) signal.results.push_back (std::move (line));
    };
    append (Metric::phaseRad, "rad", 3, false);
    append (Metric::delayMs, "ms", 4, false);
    append (Metric::impulse, "FS", 6, true);
    append (Metric::impulse, "FS", 2, true);
    append (Metric::phaseRad, "rad", 8, false);
    append (Metric::responseDb, "dB", 7, false);
    append (Metric::decay, "dB", 10, true);
    // A frequency must be covered by the same-run pink coherence witness
    // across its full width. Do not use the response from another plan.
    const auto covered = [&] (double hz)
    {
        const auto ratio = std::pow (2., 1./6.);
        const auto lo = hz / ratio, hi = hz * ratio;
        double previous = 20.;
        for (std::size_t i = 0; i < 31; ++i)
        {
            const auto& z = b->spectrum[i];
            if (! has (z, 1) || ! std::isfinite (z[1]) || z[1] < previous) return false;
            const auto edge = std::ceil (z[1]);
            if (edge >= lo && (! has (z, 16) || ! (z[2] >= 0.9 && z[2] <= 1.))) return false;
            if (edge >= hi) return true;
            previous = edge;
        }
        return false;
    };
    for (std::size_t i = 32; i + 1 < a.spectrum.size(); i += 2)
    {
        const auto& first = a.spectrum[i];
        const auto& next = a.spectrum[i+1];
        if (! covered (first[0]) || ! (first[1] >= 3 && first[1] <= 16)
            || ! (first[2] >= 3 && first[2] <= 65535)) continue;
        ResultSeries line;
        line.origin = plan.origin; line.plan = plan.plan;
        line.trial = a.trial; line.revision = source.revision;
        line.metric = Metric::decay; line.unit = "dB"; line.reference = "OBSERVED";
        line.band = "1/3 OCT"; line.row = first[0];
        unsigned actual = 0;
        for (unsigned j = 0; j < static_cast<unsigned> (first[1]); ++j)
        {
            SampleBin sample;
            sample.x = j * 512000. / plan.sampleRate;
            if (static_cast<unsigned> (first[2]) & (1u << j))
            {
                sample.coherent = true;
                sample.post = j < 8 ? first[j+3] : next[j-8];
                ++actual;
            }
            else sample.missingReason = "BELOW FLOOR";
            line.bins.push_back (std::move (sample));
        }
        line.qualified = actual >= 2;
        if (line.matches (plan)) signal.results.push_back (std::move (line));
    }
}

inline bool hasHarmonicPeak (const NativeResult& p) noexcept { return p.qualifier >= 2 && p.qualifier <= 5; }
inline bool harmonicsBelowFloor (const NativeResult& p) noexcept { return p.kind == 25 && p.qualifier == 6; }

inline juce::String order (const NativeResult& p)
{
    if (! hasHarmonicPeak (p) || ! std::isfinite (p.measuredInput)
        || p.measuredInput <= 0. || ! std::isfinite (p.value)) return "NO RESOLVED ORDER";
    return "H" + juce::String (static_cast<int> (p.qualifier)) + " " + hypha::display_number::fixedAscii (p.value, 2)
        + " dBc @ " + hypha::display_number::fixedAscii (p.measuredInput, 1) + " Hz";
}
inline void autoHarmonicCard (measure_face::InventoryEntry& entry, const NativeResult& p)
{
    if (hasHarmonicPeak (p))
        entry.reading = order (p);
    else
    {
        entry.reading.clear(); entry.trend.clear(); entry.origin = {};
        entry.state = harmonicsBelowFloor (p) ? "BELOW FLOOR" : "NOT MEASURED";
    }
}

}
