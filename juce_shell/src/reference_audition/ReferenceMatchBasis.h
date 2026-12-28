#pragma once
#include <cmath>

namespace hypha::reference_audition
{
inline bool displayedMatchIsLimited (bool matching, double peakShortfallDb, double rangeShortfallDb) noexcept
{
    return matching && std::isfinite (peakShortfallDb) && std::isfinite (rangeShortfallDb)
        && (peakShortfallDb > 0.05 || std::abs (rangeShortfallDb) > 0.5);
}
}
