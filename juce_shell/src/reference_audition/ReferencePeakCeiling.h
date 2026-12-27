#pragma once
#include <algorithm>
#include <cmath>
namespace hypha::reference_audition {
inline double referencePeakCeiling(double sourcePeak,double aPeak,bool converted) noexcept {
    const double a=std::isfinite(aPeak)?aPeak:-1.0;
    return std::max({-1.0,converted?std::min(a,-0.6):a,sourcePeak});
}
inline bool referenceRateConverted(double source,double host) noexcept {
    return !std::isfinite(host)||host<=0||!std::isfinite(source)||std::abs(source-host)>0.001;
}
}
