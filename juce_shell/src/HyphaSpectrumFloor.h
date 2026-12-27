#pragma once

#include "kirin_hypha_ffi.h"
#include <juce_graphics/juce_graphics.h>
#include <array>
#include <cmath>
#include <cstdint>

// 絶対値の線は、図の下端に 3 点以上続けて張りつく所では引かない（値が無い所を床の線にしない。Kirin OS と同じ形）。
namespace hypha::spectrum_floor
{
using Heights = std::array<float, KIRIN_SPECTRUM_BAND_COUNT>;
using Shown = std::array<std::uint8_t, KIRIN_SPECTRUM_BAND_COUNT>;

inline Shown shown (const Heights& y, float bottom) noexcept
{
    constexpr std::size_t stuck = 3;
    Shown result;
    result.fill (1u);
    for (std::size_t first = 0; first < y.size();)
    {
        if (std::isfinite (y[first]) && y[first] < bottom - 1.0f) { ++first; continue; }
        auto end = first;
        while (end < y.size() && ! (std::isfinite (y[end]) && y[end] < bottom - 1.0f)) ++end;
        for (auto index = first; index < end; ++index)
            if (end - first >= stuck || ! std::isfinite (y[index])) result[index] = 0u;
        first = end;
    }
    return result;
}
}
