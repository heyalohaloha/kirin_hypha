#include "../../src/app_compare/PostHelperQuiesceShutdown.h"
#include <cassert>
#include <iostream>
int main()
{
    using hypha::app_compare::quiescePostHelperBeforeJoin;
    for (bool active : {false,true})
        for (bool workerWaiting : {false,true})
        {
            bool cancel = false, ordinarySelected = !active, wake = !workerWaiting, joined = false;
            quiescePostHelperBeforeJoin(
                [&] { assert(!joined); cancel = true; },
                [&] { assert(cancel && !joined); ordinarySelected = true; },
                [&] { assert(cancel && ordinarySelected && !joined); wake = true; },
                [&] { assert(cancel && ordinarySelected && wake); joined = true; });
            assert(joined);
        }
    std::cout << "4 quiescent selection-before-join paths; not output proof\n";
}
