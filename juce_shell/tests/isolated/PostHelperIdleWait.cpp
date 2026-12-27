#include "../../src/app_compare/PostHelperFirstCommandWait.h"
#include <cassert>
#include <future>
#include <iostream>

int main()
{
    using namespace hypha::app_compare;
    int idleCases = 0;
    for (unsigned bits = 0; bits != 32; ++bits)
        idleCases += postHelperMayWaitIdle (bits&1u,bits&2u,bits&4u,bits&8u,bits&16u);
    assert (idleCases == 1);
    assert (postHelperMayWaitIdle (true, false, false, true, false));
    assert (! postHelperMayWaitIdle (true, false, false, true, true)); // waiting for ordinary A
    PostHelperFirstCommandWait wake;
    wake.accepted();
    assert (wake.wait()); // command queued before producer enters wait
    auto waiting = std::async (std::launch::async, [&] { return wake.wait(); });
    wake.hostStateChanged();
    assert (waiting.get());
    auto second = std::async (std::launch::async, [&] { return wake.wait(); });
    wake.accepted(); // unrelated next trial can wake again
    assert (second.get());
    auto released = std::async (std::launch::async, [&] { return wake.wait(); });
    wake.close();
    assert (! released.get());
    std::cout << "32 idle states and four command/host/shutdown wake edges\n";
}
