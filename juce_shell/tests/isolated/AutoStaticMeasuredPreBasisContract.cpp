#include "../../src/measure/AutoRunComparison.h"
#include <cstdlib>
#include <limits>

using namespace hypha::measure_face::auto_comparison;
int main()
{
    const Key input{12,0,3,"L/R",Category::dynamics,Unit::dB,1000.,-24.,48000,0,-24.125};
    const Condition same{"Example host","AU",48000,480,0};
    const Run a{401,same,true,{{input,1,10,-1.}}};
    Run b{402,same,true,{{input,1,20,2.}}};
    const auto ready = compare(a,b);
    if (ready.rows.size() != 1 || ready.rows[0].delta != 3.
        || ready.rows[0].key.measuredPreDbfs != -24.125) return EXIT_FAILURE;
    b.ordinary[0].key.measuredPreDbfs = -24.25; // identical command, distinct measured PRE
    if (!compare(a,b).rows.empty()) return EXIT_FAILURE;
    b.ordinary[0].key.measuredPreDbfs.reset();
    if (!compare(a,b).rows.empty()) return EXIT_FAILURE;
    auto aMissing = a;
    aMissing.ordinary[0].key.measuredPreDbfs.reset();
    const auto noBasis = compare(aMissing,b);
    if (! noBasis.rows.empty() || noBasis.cards[2].unavailable != 1) return EXIT_FAILURE;
    b.ordinary[0].key.measuredPreDbfs = std::numeric_limits<double>::quiet_NaN();
    if (!compare(a,b).rows.empty()) return EXIT_FAILURE;
    // Frequency gain rows keep the ordinary commanded-level slice convention.
    auto gain = input; gain.recipe = 11; gain.category = Category::amplitude; gain.measuredPreDbfs.reset();
    const Run qa{50,same,true,{{gain,1,10,0.}}}, qb{60,same,true,{{gain,1,20,0.}}};
    const auto regular = compare(qa,qb);
    return regular.rows.size() == 1 && regular.rows[0].delta == 0. ? EXIT_SUCCESS : EXIT_FAILURE;
}
