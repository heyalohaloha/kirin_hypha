#pragma once
#include "../HyphaDisplayNumber.h"

// Included only by ProductController.cpp.
// Publish only committed points of the same physical static sweep.
// Missing bins are not filled from commanded levels or other runs.
void exposeStaticSeries (const hypha::measure_face::AutoSnapshot& source,
                         hypha::measure_face::SignalSnapshot& signal)
{
    using namespace hypha::measure_face;
    signal.results.clear();
    auto& plan = signal.selection;
    if (plan.edited || ! plan.locked || ! source.revision) return;
    const auto* selected = source.lookup (plan.origin);
    if (! selected || ! sameSelection (plan, selected->selection) || ! selected->trial) return;
    if (plan.recipeCode == 44) return hypha::signal_product::exposeLoad (source, signal, *selected);
    if (plan.recipeCode == 23) return hypha::signal_product::spectral::expose (source, signal, *selected);
    if (plan.recipeCode == 13) return hypha::signal_product::spectral::pinkSeries (source, signal, *selected);
    if (plan.recipeCode == 10) return hypha::signal_product::measured::roundtrip (source, signal, *selected);
    if (plan.recipeCode >= 40 && plan.recipeCode <= 42) return hypha::signal_product::measured::residualSeries (source, signal, *selected);
    if (plan.recipeCode == 11) return hypha::signal_product::measured::levelGrid (source, signal, *selected);
    if (plan.recipeCode == 19 || plan.recipeCode == 26)
        return hypha::signal_product::measured::timeSeries (source, signal, *selected);
    if (plan.recipeCode == 21)
        return hypha::signal_product::measured::envelopeSeries (source, signal, *selected);
    if (plan.recipeCode == 25 || plan.recipeCode == 27 || plan.recipeCode == 28 || plan.recipeCode == 30)
        return hypha::signal_product::measured::harmonicSeries (source, signal, *selected);
    if (hypha::signal_product::matrix_read::axis (plan.recipeCode))
        return hypha::signal_product::matrix_read::expose (source, signal, *selected);
    if (plan.recipeCode != 12)
    {
        if (! hypha::signal_product::appendLevelSeries (signal, *selected, source.revision))
            signal.results.clear();
        return;
    }
    ResultSeries series;
    series.origin = plan.origin; series.plan = plan.plan;
    series.trial = selected->trial;
    series.revision = source.revision;
    series.metric = Metric::staticDb; series.unit = "dBFS";
    series.reference = "PRE";
    const auto hz = plan.segments[plan.focus].hz;
    series.band = hz == 1000. ? juce::String ("1 kHz") : hypha::display_number::fixedAscii (hz, 1) + " Hz";
    for (const auto& point : source.points)
    {
        const auto& s = point.selection;
        if (s.recipeCode == 18 && ! point.measured && point.trial && point.measuredInput && std::isfinite (*point.measuredInput)
            && s.origin.run == plan.origin.run && s.plan == plan.plan && s.sampleRate == plan.sampleRate
            && s.buffer == plan.buffer && s.host == plan.host && s.format == plan.format)
        {
            SampleBin missing;
            missing.x = *point.measuredInput;
            missing.missingReason = point.varying ? "UNSETTLED" : "NO QUIET REFERENCE";
            series.bins.push_back (missing);
            continue;
        }
        if (! point.selectable() || s.origin.run != plan.origin.run || s.recipeCode != 12 || s.plan != plan.plan
            || ! point.measuredInput || ! std::isfinite (*point.measuredInput) || ! point.trial || s.edited
            || s.sampleRate != plan.sampleRate || s.buffer != plan.buffer || s.host != plan.host || s.format != plan.format
            || s.segments[s.focus].hz != plan.segments[plan.focus].hz) continue;
        const double pre = *point.measuredInput;
        SampleBin bin;
        bin.x = pre;
        bin.pre = pre;
        bin.coherent = true;
        bin.low = point.low;
        bin.high = point.high;
        if (! point.varying)
        {
            bin.delta = point.delta;
            bin.post = pre + point.delta;
        }
        else
        {
            bin.coherent = false;
            bin.missingReason = point.reason ? hypha::signal_product::levelReason (point.reason) : "VARYING";
        }
        series.bins.push_back (bin);
    }
    std::sort (series.bins.begin(), series.bins.end(), [] (const auto& a, const auto& b) { return a.x < b.x; });
    if (! selected->measuredInput || series.bins.empty()) return;
    const auto i = std::find_if (series.bins.begin(), series.bins.end(),
                                [&] (const auto& b) { return b.x == *selected->measuredInput; });
    if (i == series.bins.end()) return;
    series.focus = static_cast<std::size_t> (i - series.bins.begin());
    series.qualified = true;
    series.band << hypha::signal_product::measured::transferFit (series);
    if (series.matches (plan)) signal.results.push_back (std::move (series));
}
