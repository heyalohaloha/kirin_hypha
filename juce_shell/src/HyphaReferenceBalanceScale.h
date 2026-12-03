#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <vector>

// BALANCE の図の目盛：横は周波数の対数、縦は dB。範囲の帯は曲ごとの値の分位。
namespace hypha::reference_ui::balance_scale
{
inline constexpr double minimumHz = 20.0, maximumHz = 20'000.0, minimumDb = -90.0, maximumDb = -6.0;

inline float xFor (double hz, juce::Rectangle<float> area)
{
    const auto normalized = std::log (juce::jlimit (minimumHz, maximumHz, hz) / minimumHz) / std::log (maximumHz / minimumHz);
    return area.getX() + static_cast<float> (normalized) * area.getWidth();
}

inline float yFor (double db, juce::Rectangle<float> area)
{
    return area.getBottom() - static_cast<float> ((juce::jlimit (minimumDb, maximumDb, db) - minimumDb)
                                                  / (maximumDb - minimumDb)) * area.getHeight();
}

inline double percentile (std::vector<double> values, double fraction)
{
    std::sort (values.begin(), values.end());
    const auto position = fraction * static_cast<double> (values.size() - 1);
    const auto lower = static_cast<size_t> (std::floor (position));
    const auto upper = std::min (values.size() - 1, lower + 1);
    return values[lower] + (values[upper] - values[lower]) * (position - static_cast<double> (lower));
}
}
