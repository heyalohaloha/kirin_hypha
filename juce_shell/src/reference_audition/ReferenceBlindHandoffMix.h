#pragma once
#include <algorithm>

namespace hypha::reference_audition
{
inline float loweredBlindHandoffSample (float dry, float blind, const float* returns,
                                        const float* weights, int count) noexcept
{
    float weight = 0.0f, source = 0.0f;
    for (int i = 0; i < count; ++i)
    {
        if (weights[i] <= 0.0f) continue;
        weight += weights[i];
        source += returns[i] - (1.0f - weights[i]) * dry;
    }
    const auto scale = 1.0f / std::max (1.0f, weight);
    return blind * (1.0f - weight * scale) + source * scale;
}
}
