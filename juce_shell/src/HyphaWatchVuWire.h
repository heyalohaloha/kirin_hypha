#pragma once
#include "HyphaVuNeedleMotion.h"
#include <cmath>
#include <cstdint>

namespace hypha::hybrid_vu
{
// What the Watch wire carries for one needle. The moving-coil model swings 1.25% of a fall
// below zero; only the exported copy is clamped, as v2 does. The model's signed state,
// its velocity and the in-plug-in needle are not touched. NaN stays NaN for the reader to reject.
inline double wireNeedle (double position) noexcept { return position < 0.0 ? 0.0 : position; }

// One interior point of the v1 batch: { offset us, left, right, left velocity, right velocity }.
// False means the point cannot be a measured needle and the whole batch is dropped.
inline bool packWatchVuPoint (const LiveCheckpoint& q, int channels, std::int32_t* next) noexcept
{
    const auto l = q.needles[0], r = q.needles[1];
    if (! std::isfinite (q.aheadSeconds) || q.aheadSeconds < 0.0 || q.aheadSeconds > 1.0
        || ! std::isfinite (l.value) || ! std::isfinite (l.velocity)
        || (channels == 2 && (! std::isfinite (r.value) || ! std::isfinite (r.velocity)))
        || l.value > 64.0 || std::abs (l.velocity) > 1000000.0
        || (channels == 2 && (r.value > 64.0 || std::abs (r.velocity) > 1000000.0)))
        return false;
    next[0] = static_cast<std::int32_t> (q.aheadSeconds * 1000000.0);
    next[1] = static_cast<std::int32_t> (wireNeedle (l.value) * 10000.0);
    next[2] = channels == 2 ? static_cast<std::int32_t> (wireNeedle (r.value) * 10000.0) : 0;
    next[3] = static_cast<std::int32_t> (l.velocity * 100.0);
    next[4] = channels == 2 ? static_cast<std::int32_t> (r.velocity * 100.0) : 0;
    return true;
}
}
