#pragma once

#include <algorithm>
#include <cmath>

namespace hypha::fractional_raster
{
// Only used with editor-local dimensions already capped by the editor resize contract.
// Each output texel retains its nominal 1/scale logical pitch; covering the far edge
// must not stretch the whole layer by an extra fractional pixel.
inline float scaleFor (float reported) noexcept
{
    return std::isfinite (reported) ? std::clamp (reported, 1.0f, 4.0f) : 1.0f;
}

inline int coveringExtent (int logical, float scale) noexcept
{
    return std::max (1, static_cast<int> (std::ceil (static_cast<double> (logical) * scale)));
}
}
