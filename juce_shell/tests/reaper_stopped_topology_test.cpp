#include "../src/live_compare/ReaperStoppedTopology.h"
#undef NDEBUG // the checks below must also run in a Release build
#include <cassert>
#include <cstdio>
using hypha::live_compare::reaperStoppedTopology;
int main()
{
    constexpr std::uintptr_t tabA = 0x502700, tabB = 0x506300;
    constexpr int revision = 31;
    const auto first = reaperStoppedTopology (tabA, revision);
    const auto aPost = reaperStoppedTopology (tabA, revision);
    const auto aMaster = reaperStoppedTopology (tabA, revision);
    const auto otherTab = reaperStoppedTopology (tabB, revision);
    assert (first && first == aPost && first == aMaster);
    assert (first != otherTab && reaperStoppedTopology (tabA, revision + 1) != first);
    assert (reaperStoppedTopology (0, revision) == 0 && reaperStoppedTopology (tabA, -1) == 0);
    // Existing registry equality must no longer match either a wrong tab's pair or its master.
    assert (!(otherTab == first && otherTab == aPost));
    std::puts ("REAPER same-project / other tab / edit / unknown topology");
}
