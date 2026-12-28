#include "../../src/signal/PassiveObservation.h"
#include "../../src/signal/StoppedAuMeasurePolling.h"
#include <cstdlib>
#define REQUIRE(x) do { if (! (x)) std::abort(); } while (false)
using namespace hypha::signal_product;
using State = PassiveObservation::ReadState;
int main()
{
    constexpr Word ms = 1000000, base = 1000 * ms;
    constexpr int showing = stoppedAuMeasurePollingMs (false, true, false, true, true);
    static_assert (showing == 50 && stoppedAuMeasurePollingMs (false, true, false, true, false) == 250);
    static_assert (stoppedAuMeasurePollingMs (false, true, false, false, true) == 250);
    static_assert (stoppedAuMeasurePollingMs (true, true, false, true, true) == 10);
    NativeBlockFacts b {};
    b.tick=base+55*ms; b.prepare=3; b.wrapper=1; b.rate=48000;
    b.frames=480; b.channels=2; b.precision=32; b.source=2; b.render=4096;
    b.position=12000; b.positionValid=b.recording=b.transport=1;
    PassiveObservation pre, post;
    HostEvidence got {}; State why {};
    REQUIRE (! pre.read (got, base+50*ms, &why) && why==State::noRecentCallback);
    REQUIRE (! post.read (got, base+50*ms, &why) && why==State::noRecentCallback);
    REQUIRE (! pre.observeNativeBlock (b));
    REQUIRE (! pre.read (got, base+100*ms, &why) && why==State::gathering);
    REQUIRE (! post.read (got, base+100*ms)); // no cross-side proof
    auto next=b; next.tick+=10*ms; next.render+=next.frames;
    REQUIRE (pre.observeNativeBlock (next));
    REQUIRE (! post.observeNativeBlock (b));
    REQUIRE (! post.read (got, base+100*ms)); // one block must not become ready
    REQUIRE (post.observeNativeBlock (next));
    REQUIRE (pre.read (got, base+2*showing*ms) && post.read (got, base+2*showing*ms));
    REQUIRE (got.frames == 480 && got.buffer == 0 && got.deviceIdentity == 0); // observation is not admission
    REQUIRE (! pre.read (got, base+250*ms) && ! post.read (got, base+250*ms));
}

static_assert (hypha::signal_product::serviceTimerNeeds50msWake (0));
static_assert (hypha::signal_product::serviceTimerNeeds50msWake (250));
static_assert (! hypha::signal_product::serviceTimerNeeds50msWake (50));
static_assert (! hypha::signal_product::serviceTimerNeeds50msWake (10));
