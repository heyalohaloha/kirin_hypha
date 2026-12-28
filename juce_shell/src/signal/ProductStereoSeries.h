#pragma once
#include "../HyphaDisplayNumber.h"
#include "ProductSpectralSeries.h"
namespace hypha::signal_product::matrix_read
{
using namespace measure_face;

inline bool axis (std::uint32_t kind) { return kind >= 32 && kind <= 35; }

inline bool adjacent (const ObservedPoint& a, const ObservedPoint& b)
{
    const auto& x = a.selection;
    const auto& y = b.selection;
    return axis (x.recipeCode) && (x.recipeCode % 2u == 0) && y.recipeCode == x.recipeCode + 1
        && x.usable() && y.usable() && x.origin.valid() && y.origin.valid() && x.origin.run == y.origin.run
        && x.origin.ordinal + 1 == y.origin.ordinal && x.plan == y.plan && x.repeats == 3 && y.repeats == 3
        && ! x.edited && ! y.edited && x.locked && y.locked && a.trial && b.trial && a.trial != b.trial
        && x.calibration == y.calibration && x.host == y.host && x.buffer == y.buffer && x.format == y.format
        && x.sampleRate == y.sampleRate && a.spectrum.size() == 32 && b.spectrum.size() == 32
        && a.measured && b.measured && ! a.varying && ! b.varying
        && x.segments[x.focus].frames == 131072 && y.segments[y.focus].frames == 131072
        && x.segments[x.focus].seed == y.segments[y.focus].seed
        && x.segments[x.focus].peakDbfs == -18. && y.segments[y.focus].peakDbfs == -18.;
}
inline void qualify (AutoSnapshot& out)
{
    auto& row = out.rows[4];
    row.state = "PARTIAL";
    row.origin = {};
    row.reading.clear();
    row.trend.clear();
    if (out.points.size() < 2) return;
    auto& a = out.points[out.points.size()-2];
    auto& b = out.points.back();
    if (! adjacent (a, b)) return;
    std::size_t valid = 0, observations = 0, phaseValid=0;
    std::optional<double> leakage;
    for (std::size_t i = 0; i < 31; ++i)
    {
        const auto& x = a.spectrum[i]; const auto& y = b.spectrum[i];
        if (x[1] != y[1] || x[1] <= 0 || ! std::isfinite (x[1])) return;
        if(spectral::has(x,x[10]==1.?17:3)&&spectral::has(y,y[10]==1.?17:3))++phaseValid;
        if (! spectral::has (x, 3) || ! spectral::has (y, 3)) continue;
        ++valid;
        for (const auto* z : { &x, &y })
            if (spectral::has (*z, 15) && std::isfinite ((*z)[6]))
            {
                ++observations;
                if (! leakage || (*z)[6] > *leakage) leakage = (*z)[6];
            }
    }
    if (valid == 0 && phaseValid==0) return;
    a.coherent = b.coherent = true;
    row.origin = b.selection.origin;
    row.reading = b.selection.recipeCode == 33 ? "L/R " : "M/S ";
    row.reading << juce::String (static_cast<int> (valid)) << "/31";
    if (leakage) row.reading << " XT " << hypha::display_number::fixedAscii (*leakage, 2) << " dB";
    if (valid == 31 && observations == 62 && leakage) row.state.clear();
}
inline void expose (const AutoSnapshot& src, SignalSnapshot& signal, const ObservedPoint& selected)
{
    const auto& s = signal.selection;
    const ObservedPoint *a = nullptr, *b = nullptr;
    for (const auto& point : src.points)
    {
        const bool left = adjacent (selected, point);
        if (left || adjacent (point, selected))
        {
            if (a) return;
            a = left ? &selected : &point;
            b = left ? &point : &selected;
        }
    }
    if (! a || ! b || ! a->selectable() || ! b->selectable()) return;
    const auto axisName = [] (const ObservedPoint& p) { return p.selection.segments[p.selection.focus].channel; };
    const auto append = [&] (const ObservedPoint& z, const juce::String& name, unsigned mask, int column, bool diff)
    {
        ResultSeries r;
        r.origin = s.origin; r.plan = s.plan; r.trial = selected.trial; r.revision = src.revision;
        r.metric = Metric::stereo; r.unit = column == 3 || column == 5 ? "rad" : "dB";
        r.reference = name; r.band = axisName (*a) + "/" + axisName (*b);
        for (std::size_t i=0; i<31; ++i)
        {
            const auto& d = z.spectrum[i];
            SampleBin bin;
            bin.x = d[1];
            if (! spectral::has (d, 1) || ! std::isfinite (bin.x) || (! r.bins.empty() && r.bins.back().x >= bin.x)) return;
            const bool phase=column==3||column==5;
            const auto witness=[phase](const auto& q,unsigned m){
                if(phase&&q[10]==1.)m=m==3?17u:33u;
                return spectral::has(q,m);
            };
            const bool joint=diff ? witness(a->spectrum[i],3)&&witness(b->spectrum[i],3) : true;
            if (witness(d,mask)&&joint)
            {
                double v = d[column];
                if (diff) v -= b->spectrum[i][column];
                if (diff && column == 3) v = std::atan2 (std::sin (v), std::cos (v));
                if (! std::isfinite (v)) return;
                bin.post = v; bin.coherent = true;
                if (! r.qualified) r.focus = i;
                r.qualified = true;
            }
            else {const unsigned bits=column==2||column==3?64u:column==4||column==5?128u:192u;
                const auto tail=[bits](const auto& q){return q[10]==1.&&(spectral::has(q,64u)&& (bits&64u)||spectral::has(q,128u)&&(bits&128u));};
                bin.missingReason=(tail(d)||(diff&&(tail(a->spectrum[i])||tail(b->spectrum[i]))))?"The sweep ended before this frequency settled.":"NO QUALIFIED AXIS";}
            r.bins.push_back (std::move (bin));
        }
        if (r.matches (s)) signal.results.push_back (std::move (r));
    };
    const auto aa = axisName (*a), bb = axisName (*b);
    append (*a, aa + "-" + bb + " GAIN", 3, 2, true);
    append (*a, aa + "-" + bb + " PHASE", 3, 3, true);
    const auto channels = [&] (const ObservedPoint& p, juce::String from, juce::String to)
    {
        append (p, from + ">" + from, 3, 2, false);
        append (p, from + ">" + from + " PHASE", 3, 3, false);
        append (p, from + ">" + to, 5, 4, false);
        append (p, from + ">" + to + " PHASE", 5, 5, false);
        append (p, from + ">" + to + " XT", 15, 6, false);
    };
    channels (*a, aa, bb); channels (*b, bb, aa);
}
}
