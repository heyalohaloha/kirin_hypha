#include "../src/HyphaSpectrumProbeSupport.h"
#include <cassert>

int main()
{
    using hypha::spectrum_probe::numericAvailable;
    bool support[2] = {false, false};
    const auto check = [&] (unsigned i) { return support[i]; };
    assert(!numericAvailable(0, 1, 0.5f, check));
    support[0] = true;
    assert(numericAvailable(0, 1, 0.0f, check));
    assert(!numericAvailable(0, 1, 0.5f, check));
    assert(!numericAvailable(0, 1, 1.0f, check));
    support[1] = true;
    assert(numericAvailable(0, 1, 0.5f, check));
    support[0] = false;
    assert(numericAvailable(0, 1, 1.0f, check));
    assert(numericAvailable(1, 1, 0.0f, check));

    using hypha::spectrum_probe::weakestContribution;
    const unsigned shown[2] { 2, 0 }, newest[2] { 0, 2 };
    const auto paint = [&] (unsigned i) { return shown[i]; };
    const auto future = [&] (unsigned i) { return newest[i]; };
    assert(weakestContribution(0, 1, 0.0f, paint) == 2);
    assert(weakestContribution(0, 1, 1.0f, paint) == 0);
    assert(weakestContribution(0, 1, 0.45f, paint) == 0);
    assert(weakestContribution(0, 0, 0.45f, paint) == 2);
    assert(weakestContribution(0, 1, 0.0f, paint) != weakestContribution(0, 1, 0.0f, future));
}
