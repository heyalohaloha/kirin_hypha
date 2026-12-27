#pragma once
#include "../HyphaDisplayNumber.h"
#include "ProductSpectralSeries.h"
#include "ProductSignalApi.h"
#include "ProductTemporalReasons.h"
#include <limits>
#include <algorithm>
// Non-RT immutable point set. Do not derive a missing value from a preset,
// record history in RT, or use a fitted threshold as a measured point.
namespace hypha::signal_product::measured
{
using namespace measure_face;

inline ResultSeries lineFor (const ObservedPoint& p, std::uint64_t revision, Metric m,
                             const char* unit, juce::String reference, juce::String band)
{
    ResultSeries s;
    s.origin = p.selection.origin;
    s.plan = p.selection.plan;
    s.revision = revision;
    s.trial = p.trial;
    s.metric = m;
    s.unit = unit;
    s.reference = std::move (reference);
    s.band = std::move (band);
    return s;
}

inline void put (ResultSeries& s, double x, std::optional<double> value,
                 const char* missing = "NO QUALIFIED RETURN")
{
    SampleBin q;
    q.x = x;
    if (value && std::isfinite (*value))
    {
        q.post = *value;
        q.coherent = true;
        if (! s.qualified) s.focus = s.bins.size();
        s.qualified = true;
    }
    else q.missingReason = missing;
    s.bins.push_back (std::move (q));
}

// One physical trial: paired full-cycle RMS, sampled at the actual
// centres in the last receipt. Do not draw the 63% scalar as a dB curve.
inline void envelopeSeries (const AutoSnapshot& src, SignalSnapshot& dst, const ObservedPoint& p)
{
    const auto& plan = p.selection;
    if (! p.selectable() || p.varying || ! p.trial || p.spectrum.size() != 32 || ! plan.locked
        || plan.edited || plan.repeats != 3 || plan.recipeCode != 21
        || plan.segments[plan.focus].frames != 6ULL * plan.sampleRate) return;
    auto series = lineFor (p, src.revision, Metric::envelopeDb, "dBFS", "RMS", "L");
    if (p.levels)
    {
        const auto& med = (*p.levels)[1];
        const auto ms = [&] (int i) {
            if (med[i] < 0.1) return juce::String ("<0.1");
            if (i >= 2 && med[i] >= 100.) return juce::String (juce::roundToInt (med[i]));
            return hypha::display_number::fixedAscii (med[i], 1);
        };
        series.band << " MED3 63/10-90% A" << ms (0) << "/" << ms (1) << " R" << ms (2) << "/" << ms (3) << "ms";
    }
    for (const auto& w : p.spectrum)
    {
        if ((w[0] != 0. && w[0] != 1.) || ! std::isfinite (w[1]) || w[1] <= 0. || w[1] >= 6000.
            || (! series.bins.empty() && series.bins.back().x >= w[1])) return;
        SampleBin bin;
        bin.x = w[1];
        if (w[0] == 1. && std::isfinite (w[2]) && std::isfinite (w[3]) && std::isfinite (w[3] - w[2]))
        {
            bin.pre = w[2]; bin.post = w[3]; bin.delta = w[3] - w[2];
            bin.coherent = true;
            if (! series.qualified) series.focus = series.bins.size();
            series.qualified = true;
        }
        else bin.missingReason = "NO PAIRED RMS";
        series.bins.push_back (std::move (bin));
    }
    if (series.matches (dst.selection)) dst.results.push_back (std::move (series));
}


// Level calibration is never inferred from a time measurement. The three
// independent sync receipts already passed the pilot consistency check.
// This does not create a hardware calibration, a dBu value, or a new take.
inline void roundtrip (const AutoSnapshot& src, SignalSnapshot& dst, const ObservedPoint& p)
{
    const auto& plan = p.selection;
    if (! p.selectable() || ! p.trial || ! p.levels || plan.edited || ! plan.locked
        || plan.recipeCode != 10 || plan.calibration || plan.repeats != 3
        || plan.segments[plan.focus].wave != Wave::chirp) return;
    auto s = lineFor (p, src.revision, Metric::loopback, "samples", "UNCALIBRATED", "SYNC");
    std::array<double, 3> observed {};
    for (unsigned i = 0; i < observed.size(); ++i)
    {
        const auto lag = (*p.levels)[i][0];
        if (! std::isfinite (lag) || lag < 0.) return;
        observed[i] = lag;
        put (s, static_cast<double> (i+1), lag);
    }
    std::sort (observed.begin(), observed.end());
    if (observed[2] - observed[0] >= 1. || observed[1] != p.delta || ! s.matches (dst.selection)) return;
    dst.results.push_back (std::move (s));
}


// Settling is optional, including on a repeat whose predecessor settled.
// The three sorted times may legitimately contain measured zero.
inline void timeEvidence (ObservedPoint& dst, const NativeResult& n)
{
    dst.levels.reset();
    const auto code = dst.selection.recipeCode;
    if (n.count != 3 || ! n.receipt || dst.trial != n.receipt || dst.selection.plan != n.plan) return;
    if (code == 21 && (n.kind == 21 || n.kind == 11) && ! n.qualifier)
    {
        for (std::size_t k = 0; k < 4; ++k)
        {
            const auto lo = n.levels[0][k], med = n.levels[1][k], hi = n.levels[2][k];
            if (! (lo > 0. && lo <= med && med <= hi && hi <= 2000. && hi - lo <= (k < 2 ? 0.1 : 1.))) return;
        }
        if (n.value == n.levels[1][0]) dst.levels = n.levels;
        return;
    }
    if ((code != 19 && code != 26) || (n.kind != code && n.kind != 9) || n.qualifier != 1) return;
    const auto& v = n.levels[0];
    if (v[0] >= 0. && v[0] <= v[1] && v[1] <= v[2] && std::isfinite (v[2])
        && v[2] <= (code == 26 ? 10. : 1000.)) dst.levels = n.levels;
}
// The native worker supplies only the last accepted take, at exact sample
// positions within its own plan. No invented quiet, interpolation or peak
// estimates. A missing trace never takes its predecessor's place.
inline void timeSeries (const AutoSnapshot& src, SignalSnapshot& dst, const ObservedPoint& p)
{
    const auto& plan = p.selection;
    if (! p.selectable() || p.varying || ! p.trial || p.spectrum.size() != 32 || ! plan.locked
        || plan.edited || plan.repeats != 3 || (plan.recipeCode != 19 && plan.recipeCode != 26)) return;
    const bool burst = plan.recipeCode == 26;
    const auto frames = plan.segments[plan.focus].frames;
    const auto fs = plan.sampleRate;
    if ((burst && (fs % 100 != 0 || frames != 21ULL * fs / 100)) || (! burst && frames != fs)) return;
    if (! (p.low >= 0. && p.low <= p.delta && p.delta <= p.high && std::isfinite (p.high))) return;
    auto number = [] (double v) { return v > 0. && v < 0.001 ? juce::String ("<0.001") : hypha::display_number::fixedAscii (v, 3); };
    juce::String label = "L  MED3  OVER ";
    label << number (p.delta) << "%  SETTLE ";
    if (p.levels) label << number ((*p.levels)[0][1]) << "ms";
    else label << juce::String::fromUTF8 (u8"—");
    auto wave = lineFor (p, src.revision, Metric::impulse, "FS", burst ? "BURST" : "STEP", label);
    auto env = lineFor (p, src.revision, Metric::impulse, "FS", "BURST ENVELOPE", label);
    auto add = [] (ResultSeries& series, const std::array<double, 11>& w, unsigned slot)
    {
        if (! std::isfinite (w[slot]) || ! std::isfinite (w[slot+1])
            || ! std::isfinite (w[slot+1] - w[slot])) return false;
        SampleBin bin;
        bin.x = w[1]; bin.pre = w[slot]; bin.post = w[slot+1];
        bin.delta = w[slot+1] - w[slot]; bin.coherent = true;
        series.bins.push_back (std::move (bin));
        return true;
    };
    for (const auto& w : p.spectrum)
    {
        if (w[0] != (burst ? 3. : 1.) || ! std::isfinite (w[1]) || w[1] < 0. || w[1] * fs >= 1000. * frames
            || (! wave.bins.empty() && wave.bins.back().x >= w[1]) || ! add (wave, w, 2)
            || (burst && (w[4] < 0. || w[5] < 0. || ! add (env, w, 4)))) return;
    }
    wave.focus = env.focus = burst ? 1 : 3;
    wave.qualified = env.qualified = true;
    if (! wave.matches (dst.selection) || (burst && ! env.matches (dst.selection))) return;
    dst.results.push_back (std::move (wave));
    if (burst) dst.results.push_back (std::move (env));
}

inline void harmonicSeries (const AutoSnapshot& src, SignalSnapshot& dst, const ObservedPoint& p)
{
    if (! p.selectable() || ! p.trial || p.spectrum.size() != 32) return;
    const auto& plan = p.selection;
    if (plan.recipeCode == 25)
    {
        for (int k=0; k<4; ++k)
        {
            auto s = lineFor (p, src.revision, Metric::harmonicDbc, "dBc", "H" + juce::String (k+2), "SWEEP");
            for (std::size_t i=0;i<31;++i)
            {
                const auto& d = p.spectrum[i];
                if (! std::isfinite (d[1]) || d[1] <= 0 || (! s.bins.empty() && d[1] <= s.bins.back().x)) return;
                put (s, d[1], spectral::has (d, 1u << k) ? std::optional<double> { d[2+k] } : std::nullopt);
            }
            if (s.matches (dst.selection)) dst.results.push_back (std::move (s));
        }
    }
    else if (plan.recipeCode == 27 || plan.recipeCode == 28 || plan.recipeCode == 30)
    {
        auto s = lineFor (p, src.revision, Metric::harmonicDbc, "dBc", "POST / FUNDAMENTAL", "HARMONICS");
        const auto hz = plan.segments[plan.focus].hz;
        if (! std::isfinite (hz) || hz <= 0.) return;
        for (std::size_t i=0;i<192 && (2+i)*hz <= plan.sampleRate * 0.5;++i)
        {
            const auto& d = p.spectrum[i/6];
            put (s, (2+i)*hz, spectral::has (d, 1u << (i%6)) ? std::optional<double> { d[1+i%6] } : std::nullopt, p.levelFocus >= 5 && p.levelFocus <= 8 ? temporalReason (p.levelFocus) : "NO QUALIFIED RETURN");
        }
        if (s.matches (dst.selection)) dst.results.push_back (std::move (s));
    }
}

inline void levelGrid (const AutoSnapshot& src, SignalSnapshot& dst, const ObservedPoint& p)
{
    auto s = lineFor (p, src.revision, Metric::responseDb, "dB", "POST / PRE", "LEVEL x FREQ");
    auto thd = lineFor (p, src.revision, Metric::harmonicDbc, "dB", "THD", "LEVEL x FREQ");
    const auto& plan = p.selection;
    if (plan.recipeCode != 11 || ! p.selectable() || ! p.trial || ! p.measuredInput) return;
    std::vector<const ObservedPoint*> sorted;
    for (const auto& q : src.points)
    {
        const auto& t = q.selection;
        if (t.recipeCode != 11 || ! t.usable() || t.edited || ! t.locked || t.origin.run != plan.origin.run
            || t.plan != plan.plan || t.buffer != plan.buffer || t.sampleRate != plan.sampleRate
            || t.host != plan.host || t.format != plan.format || ! q.trial
            || t.segments[t.focus].peakDbfs != plan.segments[plan.focus].peakDbfs) continue;
        sorted.push_back (&q);
    }
    const auto hz = [] (const ObservedPoint* q) { return q->selection.segments[q->selection.focus].hz; };
    std::sort (sorted.begin(), sorted.end(), [&] (const auto* a, const auto* b) { return hz (a) < hz (b); });
    for (const auto* q : sorted)
    {
        const auto x = hz (q);
        if (x <= 0 || (! s.bins.empty() && x <= s.bins.back().x)) return;
        // Do not join across an unobserved frequency, including a skipped
        // gain cell. Never use a fake gain to span a missing 1/3 octave.
        if (! s.bins.empty() && x > 1.31*s.bins.back().x)
        {
            const auto gap = std::sqrt (s.bins.back().x*x);
            put (s, gap, std::nullopt);
            put (thd, gap, std::nullopt);
        }
        const bool valid = q->selectable() && q->measuredInput && std::isfinite (*q->measuredInput) && ! q->varying;
        put (s, x, valid ? std::optional<double> { q->delta } : std::nullopt,
             q->reason ? levelReason (q->reason) : "NO QUALIFIED RETURN");
        put (thd, x, valid && q->levels && q->levelFocus == 1
                     ? std::optional<double> { (*q->levels)[0][0] } : std::nullopt);
        if (q->selection.origin == plan.origin)
        {
            s.focus = s.bins.size()-1;
            thd.focus = thd.bins.size()-1;
        }
    }
    if (s.matches (dst.selection)) dst.results.push_back (std::move (s));
    if (thd.matches (dst.selection)) dst.results.push_back (std::move (thd));
}

struct Fit { double slope {}, intercept {}, residual {}; };
inline std::optional<Fit> regression (const std::vector<SampleBin>& input, std::size_t begin, std::size_t end)
{
    const auto n = static_cast<double> (end-begin);
    if (n < 3) return {};
    double x = 0., y = 0.;
    for (auto i=begin;i<end;++i)
    {
        if (! input[i].coherent || ! input[i].post || ! std::isfinite (*input[i].post)) return {};
        x += input[i].x/n;
        y += *input[i].post/n;
    }
    double xx=0., xy=0.;
    for (auto i=begin;i<end;++i)
    {
        xx += (input[i].x-x)*(input[i].x-x);
        xy += (input[i].x-x)*(*input[i].post-y);
    }
    if (xx <= 0.) return {};
    const double m = xy/xx, b = y-m*x;
    double e=0.;
    for (auto i=begin;i<end;++i)
    {
        const double diff = *input[i].post-(b+m*input[i].x);
        e += diff*diff;
    }
    if (! std::isfinite (e) || m < 0. || m > 20.) return {};
    return Fit { m,b,e };
}
// Two fitted lines only, with a genuinely observed fine grid on both
// sides. Refuse nonunique knees and holes instead of forcing a threshold.
inline juce::String transferFit (const ResultSeries& curve)
{
    const auto& v = curve.bins;
    if (v.size()<7 || curve.metric!=Metric::staticDb || ! curve.qualified) return {};
    for (std::size_t i=1;i<v.size();++i)
        if (! (v[i].x>v[i-1].x) || v[i].x-v[i-1].x>3.001) return {};
    auto best = std::numeric_limits<double>::infinity();
    std::optional<double> knee, ratio;
    for (std::size_t split=3;split+3<=v.size();++split)
    {
        if (v[split].x-v[split-1].x>0.501) continue;
        const auto lo=regression(v,0,split), hi=regression(v,split,v.size());
        if (! lo || ! hi || std::abs(lo->slope-hi->slope)<0.02 || hi->slope<=0.00001) continue;
        const auto at=(hi->intercept-lo->intercept)/(lo->slope-hi->slope);
        const auto err=lo->residual+hi->residual;
        if (at<v[split-1].x-0.02 || at>v[split].x+0.02 || err>=best
            || std::sqrt(err/v.size())>0.02) continue;
        best=err; knee=at; ratio=1./hi->slope;
    }
    if (! knee || ! ratio) return {};
    return "  FIT " + hypha::display_number::fixedAscii (*knee, 2) + " dBFS / " + hypha::display_number::fixedAscii (*ratio, 2) + ":1";
}
// The badge uses the highest observed transfer in either direction.
// Use precisely those two directions on the same frequency grid. Do not
// bridge an absent pair with zero or with another matrix's measurement.
inline std::vector<float> observedLeakage (const SignalSnapshot& view, std::uint64_t trial,
                                          std::uint64_t revision)
{
    const ResultSeries *a = nullptr, *b = nullptr;
    for (const auto& series : view.results)
    {
        if (series.metric != Metric::stereo || series.unit != "dB" || ! series.reference.endsWith (" XT"))
            continue;
        if (! series.matches (view.selection) || series.trial != trial || series.revision != revision
            || series.bins.size() != 31 || b) return {};
        if (a) b = &series; else a = &series;
    }
    if (! a || ! b || a->reference == b->reference || a->band != b->band) return {};
    std::vector<float> trend;
    std::size_t valid = 0;
    for (std::size_t i = 0; i < a->bins.size(); ++i)
    {
        const auto& x = a->bins[i];
        const auto& y = b->bins[i];
        if (x.x != y.x || ! std::isfinite (x.x) || x.x <= 0 || (i && x.x <= a->bins[i-1].x))
            return {};
        std::optional<double> highest;
        for (const auto* bin : { &x, &y })
            if (bin->coherent && bin->post && std::isfinite (*bin->post)
                && (! highest || *bin->post > *highest))
                highest = *bin->post;
        trend.push_back (highest ? static_cast<float> (*highest) : std::numeric_limits<float>::quiet_NaN());
        if (highest) ++valid;
    }
    if (valid < 2) return {};
    return trend;
}

// One-way AUTO projection of the same real, versioned result as SIGNAL.
// Do not backfill old data after the current owner lost an axis or a trial.
inline void reportTrends (AutoSnapshot& source, std::uint32_t kind, void (*exposeStaticSeries) (const AutoSnapshot&,SignalSnapshot&))
{
    using namespace hypha::measure_face;
    if (source.rows.size() != 6 || ! source.revision) return;
    for (std::size_t index = 0; index < source.rows.size(); ++index)
    {
        auto& row = source.rows[index];
        const auto* point = source.lookup (row.origin);
        if (! point || ! point->trial) { row.trend.clear(); continue; }
        const auto code = point->selection.recipeCode;
        if (code != kind && ! (kind == 13 && code == 23)) continue;
        row.trend.clear();
        SignalSnapshot local;
        local.selection = point->selection;
        exposeStaticSeries (source, local);
        if (index == 3 && code == 42)
        {
            double previous = 0.;
            for (const auto& r : point->spectrum)
                if (r[3] != previous)
                {
                    previous = r[3];
                    row.trend.push_back (r[4] == 1. ? static_cast<float> (r[5]) : std::numeric_limits<float>::quiet_NaN());
                }
            continue;
        }
        if (index == 4)
        {
            row.trend = observedLeakage (local, point->trial, source.revision);
            continue;
        }
        for (const auto& series : local.results)
        {
            if (! series.matches (point->selection) || series.trial != point->trial
                || series.revision != source.revision) continue;
            const auto m = series.metric;
            if (! ((index == 0 && m == Metric::delayMs)
                || (index == 1 && m == Metric::responseDb && series.reference != "H1")
                || (index == 2 && m == Metric::staticDb)
                || (index == 3 && (m == Metric::harmonicDbc || m == Metric::imdDbc))
                || (index == 5 && m == Metric::loudness))) continue;
            // The AUTO level badge is a difference. Do not draw a different reference.
            if (index == 3 && code == 25 && ! row.reading.startsWith (series.reference + " ")) continue;
            if (index == 2 && m == Metric::staticDb)
                row.reading << hypha::signal_product::measured::transferFit (series);
            const bool delta = m == Metric::staticDb || m == Metric::loudness;
            std::size_t measured = 0;
            for (const auto& b : series.bins)
            {
                const auto value = delta ? b.delta : b.post;
                const bool actual = b.coherent && value && std::isfinite (*value);
                row.trend.push_back (actual ? static_cast<float> (*value) : std::numeric_limits<float>::quiet_NaN());
                if (actual) ++measured;
            }
            if (measured >= 2) break;
            row.trend.clear();
        }
    }
}
}
#include "ProductResidualSeries.h"
