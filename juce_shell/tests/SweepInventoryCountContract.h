#pragma once
#include "../src/signal/ProductAutoRows.h"
#include <cassert>
#include <cstring>
namespace hypha::tests { inline void verifySweepInventoryCounts() {
    using signal_product::sweepCountRange;
    for (auto state : {0.,1.,2.,3.,4.,5.,7.,8.,9.}) assert(signal_product::knownLevelState(state));
    assert(!signal_product::knownLevelState(10.));
    assert(std::strcmp(signal_product::temporalReason(9), "Noise: the value is within this range.")==0);
    assert(std::strcmp(signal_product::temporalReason(8), "Noise prevents a reliable single value.")==0);
    assert(std::strcmp(signal_product::temporalReason(5), "The level has not settled.")==0);
    assert(sweepCountRange(0.,4.,5.)); assert(!sweepCountRange(0.,4.5,5.));
    assert(!sweepCountRange(0.,4.,2147483648.));
} }
