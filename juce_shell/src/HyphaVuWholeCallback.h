#pragma once
#include <cmath>
namespace hypha::hybrid_vu
{
// Display only. A clipped take window or a new epoch never describes a full callback.
// For recording, only an intact project-clock callback too long to supply 30 distinct
// terminals/s gains intermediate observations; never infer them from file timestamps.
inline bool wantsWholeCallbackSlices (bool newEpoch, int start, int end, int total,
                                      bool recording, bool playing, bool hasPosition,
                                      double rate) noexcept
{
    if (newEpoch || start != 0 || total <= 0 || end != total) return false;
    return !recording || (playing && hasPosition && std::isfinite (rate) && rate >= 8000.0
                          && static_cast<double> (total) * 30.0 > rate);
}
}
