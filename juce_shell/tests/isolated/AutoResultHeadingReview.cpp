#include "../../src/measure/AutoResultHeading.h"
#include <cassert>
#include <initializer_list>
#include <cstdio>
using namespace hypha::measure_face;
int main()
{
    assert (autoHeading (false, false, false) == AutoHeading::ordinary); // Before / in progress / full result.
    assert (autoHeading (false, false, true) == AutoHeading::gaps);      // Finished with missing recipes.
    assert (autoHeading (false, true, false) == AutoHeading::interrupted);
    assert (autoHeading (false, true, true) == AutoHeading::interrupted); // Stale gap metadata must not reclassify an interruption.
    for (bool previousInterrupted : {false, true})
        for (bool previousGaps : {false, true})
            assert (autoHeading (true, previousInterrupted, previousGaps) == AutoHeading::noResult);
    assert (!preferCurrentAutoSummary (AutoHeading::ordinary));
    assert (preferCurrentAutoSummary (AutoHeading::gaps));
    assert (preferCurrentAutoSummary (AutoHeading::interrupted));
    assert (preferCurrentAutoSummary (AutoHeading::noResult));
    std::puts ("12 result-heading assertions passed");
}
