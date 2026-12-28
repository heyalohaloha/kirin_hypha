#pragma once
#include "ProductSignalTypes.h"
#include "ProductSignalApi.h"
#include "ProductTemporalReasons.h"

// On the message thread only. Every source value is the meter result of a
// sealed receipt. Keep the same real trial and channel for both sides; never
// subtract one side of a median from the other side of a different trial.
namespace hypha::signal_product
{
inline bool appendLevelSeries (measure_face::SignalSnapshot& signal,
                              const measure_face::ObservedPoint& observed, Word revision)
{
    using namespace measure_face;
    const auto& plan = observed.selection;
    if (! observed.selectable() || ! observed.trial || ! revision || ! plan.locked || plan.edited
        || plan.repeats != 3 || ! observed.levels || observed.levelFocus > 2
        || (plan.recipeCode != 14 && plan.recipeCode != 16 && plan.recipeCode != 17)) return false;
    const auto& values = *observed.levels;
    if (values[0][0] != 0. || values[1][0] <= 0. || values[2][0] <= values[1][0]) return false;
    for (const auto& row : values) for (auto x : row) if (! std::isfinite (x)) return false;
    const auto add = [&] (const char* reference, const char* unit, int column) {
        ResultSeries series;
        series.origin = plan.origin;
        series.plan = plan.plan;
        series.trial = observed.trial;
        series.revision = revision;
        series.metric = Metric::loudness;
        series.unit = unit;
        series.reference = reference;
        series.band = plan.segments[plan.focus].channel;
        series.focus = observed.levelFocus;
        for (const auto& row : values)
        {
            SampleBin bin;
            bin.x = row[0]; // ms since first body on this exact host-render clock
            bin.coherent = true;
            if (column)
            {
                bin.pre = row[static_cast<std::size_t> (column)];
                bin.post = row[static_cast<std::size_t> (column + 1)];
                bin.delta = *bin.post - *bin.pre;
            }
            else bin.post = row[2] - row[4]; // POST true peak minus POST sample peak only
            series.bins.push_back (std::move (bin));
        }
        series.qualified = true;
        if (! series.matches (plan)) return false;
        signal.results.push_back (std::move (series));
        return true;
    };
    if (plan.recipeCode == 16)
        return add ("INTEGRATED", "LUFS", 1) && add ("TRUE PEAK", "dBTP", 3);
    const bool ready = add ("TRUE PEAK", "dBTP", 1) && add ("SAMPLE PEAK", "dBFS", 3) && add ("INTERSAMPLE", "dB", 0);
    if (ready && observed.postClipWarning) signal.status = postClipWarningText;
    else if (signal.status == postClipWarningText) signal.status.clear();
    return ready;
}
}
