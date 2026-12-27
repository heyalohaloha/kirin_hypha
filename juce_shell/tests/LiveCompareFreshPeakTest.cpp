#include "../src/live_compare/LiveCompareFreshPeak.h"
#include <cassert>
#include <limits>
int main()
{
    using hypha::live_compare::canRestoreListenGain;
    const auto missing = std::numeric_limits<double>::quiet_NaN();
    assert(!canRestoreListenGain(6., false, -18.));
    assert(!canRestoreListenGain(6., true, missing));
    assert(canRestoreListenGain(6., true, -18.));
    assert(canRestoreListenGain(-3., false, missing));
    assert(canRestoreListenGain(0., false, missing));
    assert(!canRestoreListenGain(missing, true, -18.));
}
