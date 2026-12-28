#pragma once
#include "AutoRunComparison.h"

namespace hypha::measure_face::auto_comparison
{
// Candidate for the existing read-only result view. The caller chooses the
// slice if more than one real input condition qualifies. Frequency is the only
// varying dimension. No line interpolates across unavailable frequencies.
struct FrequencySlice
{
    std::string channel;
    unsigned repeats {}, waveform {};
    std::uint64_t frames {};
    double inputDbfs {};
    auto identity() const noexcept { return std::tie (channel, repeats, waveform, frames, inputDbfs); }
    bool operator<(const FrequencySlice& other) const noexcept { return identity() < other.identity(); }
};

struct FrequencyPlot
{
    enum class State { noComparablePoints, compactText, chooseSlice, ready };
    struct Point { double hz, aDb, bDb, deltaDb, x, y; };
    State state = State::noComparablePoints;
    std::vector<FrequencySlice> choices;
    std::vector<Point> points;
    std::optional<FrequencySlice> selected;
    double lowHz {}, highHz {}, topDeltaDb {};
    int plotLeft {}, plotTop {}, plotWidth {}, plotHeight {};
};

inline FrequencyPlot makeFrequencyPlot (const Result& result, int width, int height,
                                        const std::optional<FrequencySlice>& requested = {})
{
    FrequencyPlot plot;
    if (result.state != Result::State::ready) return plot;
    std::map<FrequencySlice, std::map<double, const Compared*>> slices;
    for (const auto& row : result.rows)
    {
        const auto& k = row.key;
        if (! valid (k) || k.recipe != 11 || k.focus != 0 || k.category != Category::amplitude
            || k.unit != Unit::dB || k.hz <= 0. || ! std::isfinite (row.a) || ! std::isfinite (row.b)
            || ! std::isfinite (row.delta) || row.delta != row.b - row.a)
            continue;
        auto& frequencies = slices[{ k.channel, k.repeats, k.waveform, k.frames, k.level }];
        const auto entry = frequencies.emplace (k.hz, &row);
        if (! entry.second) entry.first->second = nullptr;
    }
    // Values at only one frequency still belong to the text cards, not a
    // frequency plot. Distinct raw Hz whose double logs coincide are also text.
    for (auto it = slices.begin(); it != slices.end();)
    {
        auto& f = it->second;
        for (auto p = f.begin(); p != f.end();)
            if (! p->second) p = f.erase (p); else ++p;
        if (f.size() < 2 || ! (std::log (f.begin()->first) < std::log (f.rbegin()->first)))
            it = slices.erase (it);
        else { plot.choices.push_back (it->first); ++it; }
    }
    if (slices.empty()) return plot;
    // The existing text cards remain visible below this view's size budget.
    if (width < 280 || height < 125) { plot.state = FrequencyPlot::State::compactText; return plot; }
    if (! requested && slices.size() != 1) { plot.state = FrequencyPlot::State::chooseSlice; return plot; }
    if (requested && ! std::isfinite (requested->inputDbfs))
    { plot.state = FrequencyPlot::State::chooseSlice; return plot; }
    const auto picked = requested ? slices.find (*requested) : slices.begin();
    if (picked == slices.end())
    { plot.state = FrequencyPlot::State::chooseSlice; return plot; }
    plot.selected = picked->first;
    const auto& frequency = picked->second;
    plot.lowHz = frequency.begin()->first;
    plot.highHz = frequency.rbegin()->first;
    const auto logLow = std::log (plot.lowHz), logSpan = std::log (plot.highHz) - logLow;
    plot.topDeltaDb = 1.; // display scale only; a real pair with zero stays zero
    for (const auto& [_, p] : frequency) plot.topDeltaDb = std::max (plot.topDeltaDb, std::abs (p->delta));
    plot.plotLeft = 46; plot.plotTop = 20;
    plot.plotWidth = width - 46 - 22; plot.plotHeight = height - 20 - 34;
    for (const auto& [hz, p] : frequency)
    {
        const auto x = std::clamp ((std::log (hz) - logLow) / logSpan, 0., 1.);
        const auto y = (1. - p->delta / plot.topDeltaDb) * .5;
        plot.points.push_back ({ hz, p->a, p->b, p->delta,
                                 plot.plotLeft + x * plot.plotWidth, plot.plotTop + y * plot.plotHeight });
    }
    plot.state = FrequencyPlot::State::ready;
    return plot;
}
}
