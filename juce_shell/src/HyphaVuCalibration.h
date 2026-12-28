#pragma once

#include "HyphaDisplayNumber.h"
#include <array>

namespace hypha::vu_calibration
{
constexpr int defaultDbfs = -18;
constexpr std::array<int, 6> choices { -10, -12, -14, -16, -18, -20 };

constexpr bool valid (int value) noexcept
{
    for (const auto choice : choices)
        if (choice == value) return true;
    return false;
}

inline juce::String label (int value)
{
    return "0 VU = " + display_number::withMinus (juce::String (valid (value) ? value : defaultDbfs)) + " dBFS";
}
}
