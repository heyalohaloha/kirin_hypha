#include "../../src/WindowsHostIdentityProbeCadence.h"
#include <cstdlib>
#include <iostream>

using hypha::host_identity::FailedProbeCadence;
static unsigned checks;
static void require (bool b) { ++checks; if (! b) std::abort(); }

int main()
{
    constexpr std::uint64_t ms = 1'000'000;
    for (unsigned period : {10u, 50u, 250u})
    {
        for (unsigned role : {0u, 1u})
        {
            (void) role;
            FailedProbeCadence cadence;
            unsigned attempts = 0;
            for (std::uint64_t at = 1; at < 1001; at += period)
                if (cadence.due (at * ms)) ++attempts;
            require (attempts == 4);
        }
    }
    FailedProbeCadence pre, post;
    require (! pre.due (0));
    require (pre.due (10 * ms) && post.due (10 * ms));
    require (! pre.due (259 * ms));
    require (pre.due (260 * ms));
    require (! pre.due (259 * ms)); // an invalid time does not request a read
    require (pre.due (260 * ms));  // the new monotonic sequence can recover
    require (! pre.due (0));
    require (! pre.due (261 * ms));
    require (post.due (260 * ms)); // never cache data across roles
    std::cout << checks << " retry schedule assertions, no registry/audio access\n";
}
