#include "../src/measure/AutoCurrentItemSpeech.h"
#include <cassert>
#include <iostream>
#include <limits>
using namespace hypha::measure_face::current_item;
int main()
{
    constexpr Observation a { Item::Sweep,1,19,3 }, b { Item::Pink,1,20,4 }, c { Item::Gain,2,22,1 };
    constexpr auto active = Phase::active;
    AnnouncementClock gate;
    assert(! gate.select(a,Phase::pending,1,19,3,0,true,false));
    assert(! gate.select(a,active,1,19,3,1,false,false));
    const auto first = gate.select(a,active,1,19,3,0,true,false);
    assert(first && first->label == "Frequency sweep" && first->eventOrdinal == 3);
    assert(! gate.select(b,active,1,20,4,59999,true,false));
    assert(! gate.select(c,active,2,22,1,59999,true,true));
    assert(! gate.select(b,active,1,19,3,60000,true,true)); // Wrong currently displayed stamp.
    assert(! gate.select(b,Phase::stopped,1,20,4,60000,true,true));
    const auto next = gate.select(c,active,2,22,1,60000,true,true);
    assert(next && next->label == u8"レベル×周波数" && next->eventRun == 2);
    assert(! gate.select(b,active,1,20,4,59995,true,false)); // Clock goes backwards.
    assert(! gate.select(c,active,2,22,1,120000,true,false)); // Language switch, same event.
    assert(! gate.select({Item::count,2,23,3},active,2,23,3,120000,true,false));
    assert(! gate.select(b,active,1,20,4,120000,false,true));
    assert(gate.select(b,active,1,20,4,120000,true,true)); // Only a fresh confirmed snapshot, not queued.
    AnnouncementClock edge;
    const auto max = std::numeric_limits<std::uint64_t>::max();
    assert(edge.select(a,active,1,19,3,max-60'000,true,false));
    assert(edge.select(b,active,1,20,4,max,true,false));
    assert(! edge.select(c,active,2,22,1,0,true,false));
    AnnouncementClock names;
    const Observation sameFamilyAnotherTake { Item::Sweep,1,21,5 };
    assert(names.select(a,active,1,19,3,0,true,false));
    assert(! names.select(sameFamilyAnotherTake,active,1,21,5,60'000,true,false));
    assert(names.select(b,active,1,20,4,60'000,true,false));
    names.hidden();
    assert(! names.select(a,active,1,19,3,119'999,true,false)); // hiding never resets the rate limit
    std::cout << "20 independent announcement conditions\n";
}
