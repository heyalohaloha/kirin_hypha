#pragma once

#include "HyphaTimeAxisContract.h"

#include <cmath>
#include <cstddef>
#include <vector>
#include <juce_graphics/juce_graphics.h>

namespace hypha::capture_history
{
struct Layout
{
    juce::Rectangle<int> legend;
    juce::Rectangle<int> loudnessLabels;
    juce::Rectangle<int> truePeakLabels;
    juce::Rectangle<int> timeLabels;
    juce::Rectangle<float> sharedPlot;
};

// 見出しは 300% 以上で 1 行（字が左、釦が右）、狭い時は釦の行と字の行。extra は見出しの上に取る高さ。
inline Layout layoutFor (juce::Rectangle<int> area, int extra = 0)
{
    area.reduce (7, 5);
    const auto inspection = area.getWidth() >= 700;
    Layout result;
    result.legend = area.removeFromTop ((inspection ? 22 : 44) + extra);
    // End-point ticks extend seven pixels above/below the data field. Keep them
    // clear of both header rows and the time axis, including at compact sizes.
    area.removeFromTop (7);
    result.loudnessLabels = area.removeFromLeft (inspection ? 54 : 40);
    result.truePeakLabels = area.removeFromRight (inspection ? 38 : 31);
    result.timeLabels = area.removeFromBottom (inspection ? 16 : 14);
    area.removeFromBottom (9);
    result.sharedPlot = area.reduced (2, 2).toFloat();
    return result;
}

inline constexpr int controlWidth = 72, controlCount = 4;
struct Header { juce::Rectangle<int> numbers, words, controls; };
inline Header headerFor (juce::Rectangle<int> area, int extra = 0)
{
    auto legend = layoutFor (area, extra).legend;
    const bool oneRow = area.getWidth() - 14 >= 700;
    Header result;
    result.numbers = legend.removeFromTop (extra);
    result.controls = oneRow ? legend : legend.removeFromTop (22);
    result.controls = result.controls.removeFromRight (juce::jmin (controlWidth * controlCount, result.controls.getWidth()));
    // 狭い時の字の行は、右の軸の名「dBTP」の列を空ける。
    result.words = legend.withTrimmedRight (oneRow ? result.controls.getWidth() + 6 : 40);
    return result;
}

// PRE と POST の関係を示す帯。ラウドネスの線に 40px 残る高さの時だけ、図の下端に出す。
inline float chainBandHeight (const Layout& layout) noexcept
{
    constexpr float band = 30.0f, readableLine = 40.0f;
    return layout.sharedPlot.getHeight() >= band + readableLine ? band : 0.0f;
}

inline bool inChainBand (juce::Rectangle<int> area, juce::Point<float> point, int extra = 0)
{
    const auto layout = layoutFor (area, extra);
    const auto& plot = layout.sharedPlot;
    return plot.withTop (plot.getBottom() - chainBandHeight (layout)).contains (point);
}

// LEVEL Δ keeps its original indices for hover and HOLD, even as rows leave the window.
inline time_history::HistoryAxis levelAxis (const std::vector<KirinMeterHistoryEntry>& history,
                                           const KirinMeterSession* post)
{
    auto axis = time_history::selectAxis (history);
    if (post != nullptr) axis.lastObserved = post->observed_frames;
    return axis;
}

inline bool inWindow (const time_history::HistoryAxis& axis, const KirinMeterHistoryEntry& entry,
                      double sampleRate) noexcept
{
    const auto end = entry.last_observed_frames;
    return end <= axis.lastObserved && static_cast<double> (axis.lastObserved - end) <= sampleRate * 60.0;
}

// PRE's points arrive a few cells after POST measured them. The difference stays "now" as long as
// the LEVEL number itself does (one second), instead of blinking with every late publication.
inline bool isNow (const time_history::HistoryAxis& axis, const KirinMeterHistoryEntry& entry,
                   double sampleRate) noexcept
{
    const auto end = entry.last_observed_frames;
    return end <= axis.lastObserved && static_cast<double> (axis.lastObserved - end) <= sampleRate;
}

inline double normalizedHistoryX (const std::vector<KirinMeterHistoryEntry>& history,
                                   const time_history::HistoryAxis& fallbackAxis,
                                   const KirinMeterHistoryEntry& entry,
                                   std::size_t index,
                                   double sampleRate) noexcept
{
    if (! history.empty() && std::isfinite (sampleRate) && sampleRate > 0.0)
    {
        const auto latest = fallbackAxis.lastObserved;
        if (entry.last_observed_frames <= latest)
        {
            const auto ageFrames = latest - entry.last_observed_frames;
            return juce::jlimit (
                0.0, 1.0, 1.0 - static_cast<double> (ageFrames)
                                     / (sampleRate * 60.0));
        }
    }
    return time_history::normalizedX (fallbackAxis, entry, index, history.size());
}
}
