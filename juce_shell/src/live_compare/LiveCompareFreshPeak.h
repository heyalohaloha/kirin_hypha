#pragma once
#include <cmath>

namespace hypha::live_compare
{
inline bool canRestoreListenGain (double keptDb, bool haveCurrentWindow, double currentPeak) noexcept
{
    return std::isfinite (keptDb) && (keptDb <= 0.0 || (haveCurrentWindow && std::isfinite (currentPeak)));
}
}
