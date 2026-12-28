#include "../../src/HyphaVuFrameCadence.h"
#include <cassert>
#include <cstdio>
using hypha::hybrid_vu::VuFrameCadence;
void verifyVuDispatch();
namespace
{
void verifyFirstNewVuReading()
{
    using hypha::hybrid_vu::VuRevealReading;
    VuRevealReading reveal;
    reveal.reset (1000);
    assert (! reveal.accepts (990, true, true));    // last carrier value before show
    assert (! reveal.accepts (1000, true, false)); // hidden/transition silence, not present input
    assert (! reveal.accepts (1001, false, true)); // unconfirmed new copy
    assert (! reveal.accepts (0, true, true));     // no same-clock observation
    assert (reveal.accepts (1001, true, true));
    assert (reveal.accepts (1002, true, false));  // visible motion can coast normally
    reveal.reset (1100);
    assert (! reveal.accepts (1001, true, true));
    assert (reveal.accepts (1100, true, true));  // same-tick fresh reading
}
}
int main()
{
    verifyFirstNewVuReading();
    verifyVuDispatch();
    VuFrameCadence c;
    c.reset(100);
    c.displayed(115.8);
    assert(!c.needsFallback(124));
    c.displayed(132.4);
    assert(!c.needsFallback(148));
    assert(c.needsFallback(160)); // a missing native render when the editor is showing
    c.displayed(160);
    assert(!c.needsFallback(172) && c.needsFallback(184));
    c.reset(400);
    assert(!c.needsFallback(415));
    assert(!c.needsFallback(399)); // monotonic regression never issues a frame
    c.displayed(399);
    assert(!c.needsFallback(419));
    assert(c.needsFallback(420));

    // The last real display can have any phase relative to an imperfect GUI
    // timer. Throttling after the watchdog has already fired is not modelled
    // as a presentation; every tick here is an injected call of that timer.
    // A healthy 60 Hz monitor, though, must not cause fallback refresh.
    double worst = 0.0;
    unsigned missed = 0;
    for (int jitter = 0; jitter <= 40; ++jitter)
    {
        const double period = VuFrameCadence::probeMs + jitter / 10.0;
        for (int part = 1; part / 10.0 <= period; ++part)
        {
            VuFrameCadence due;
            due.reset (0);
            for (double now = part / 10.0; now < 200.0; now += period)
            {
                if (! due.needsFallback (now)) continue;
                if (now > worst) worst = now;
                if (now > 1000.0 / 30.0) ++missed;
                break;
            }
        }
    }
    VuFrameCadence healthy;
    healthy.reset (0);
    for (int cycle = 1; cycle < 120; ++cycle)
    {
        const auto vblank = cycle * (1000.0 / 60.0);
        assert (! healthy.needsFallback (vblank - 0.001));
        healthy.displayed (vblank);
    }
    std::printf ("injected probe worst %.2f ms; misses %u\\n", worst, missed);
    std::fflush (stdout);
    assert (missed == 0);
}
