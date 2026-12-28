#pragma once

#include "HyphaTheme.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <string>

// CLIP の回数を枠の中に収める。横に 2 つ並ばなければ L と R を 2 行に分け、
// それでも入らない細さの時だけ 38.3k・10.0M の形にする（数は隠さない・切らない）。
namespace hypha::clip_count
{
inline juce::String shortText (std::uint64_t value)
{
    if (value < 10'000u) return juce::String (std::to_string (value));
    const bool millions = value >= 999'950u;
    return juce::String (static_cast<double> (value) / (millions ? 1.0e6 : 1.0e3), 1) + (millions ? "M" : "k");
}

inline juce::String fitted (const juce::Font& font, const juce::String& prefix, std::uint64_t value, int width)
{
    const auto full = prefix + juce::String (std::to_string (value));
    return tabularTextWidth (font, full) <= static_cast<float> (width) ? full : prefix + shortText (value);
}

// L と R を横に並べた列の幅で両方の全桁が入らなければ 2 行。
inline int rows (const juce::Font& font, std::uint64_t left, std::uint64_t right, int columnWidth)
{
    const auto fits = [&] (const char* prefix, std::uint64_t value)
    {
        return tabularTextWidth (font, prefix + juce::String (std::to_string (value))) <= static_cast<float> (columnWidth);
    };
    return fits ("L ", left) && fits ("R ", right) ? 1 : 2;
}
}
