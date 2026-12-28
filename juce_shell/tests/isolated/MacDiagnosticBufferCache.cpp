// Standalone functional test: no Core Audio, editor, plugin, DAW, or actual device.
#include "../../src/signal/MacDiagnosticBufferCache.h"
#include <cstdlib>
#include <iostream>

using namespace hypha::signal_product;

static unsigned assertions;
static void check (bool ok)
{
    ++assertions;
    if (! ok) std::abort();
}
static constexpr Word ms = 1'000'000u;

int main()
{
    for (unsigned tick : {10u, 50u, 250u})
    {
        for (unsigned role : {0u, 1u})
        {
            MacDiagnosticBufferCache cache;
            const MacDiagnosticBufferCache::Key key {42 + role, 5, 0, 2, 48000.0};
            unsigned probes = 0;
            for (Word offset = 0; offset < 1000; offset += tick)
            {
                const auto t = (offset + 1) * ms;
                cache.beginTick();
                const auto c = cache.sample (key, t, [&]{ ++probes; return MacDeviceBufferCandidate {256, 1, 5, t}; });
                check (currentMacBufferCandidate (c, key.prepare, t));
                check (c.observedAtNs == (offset / 250 * 250 + 1) * ms);
                cache.endTick();
            }
            check (probes == 4);
        }
    }

    // Exact existing freshness rule: crossing, zero and rollback do not get a new stamp.
    check (currentMacBufferCandidate ({64, 8, 5, ms}, 5, 251 * ms));
    check (! currentMacBufferCandidate ({64, 8, 5, ms}, 5, 252 * ms));
    check (! currentMacBufferCandidate ({64, 8, 5, ms}, 5, 0));
    check (! currentMacBufferCandidate ({64, 8, 5, ms}, 6, 251 * ms));

    MacDiagnosticBufferCache cache;
    MacDiagnosticBufferCache::Key key {42, 5, 0, 2, 48000.0};
    unsigned probes = 0;
    auto tick = [&] (Word t, bool ok, Word observed = 0)
    {
        cache.beginTick();
        const auto c = cache.sample (key, t, [&]
        {
            ++probes;
            return ok ? MacDeviceBufferCandidate {64, 8, key.prepare, observed ? observed : t}
                      : MacDeviceBufferCandidate {};
        });
        cache.endTick();
        return c;
    };
    check (tick (ms, true).observedAtNs == ms);
    check (tick (250 * ms, false).observedAtNs == ms && probes == 1);
    check (! tick (251 * ms, false).deviceIdentity && probes == 2); // poll saw loss
    check (! tick (252 * ms, true).deviceIdentity && probes == 2); // no hammering on misses
    check (tick (501 * ms, true).observedAtNs == 501 * ms && probes == 3);
    ++key.prepare;
    check (tick (502 * ms, true).generation == 6 && probes == 4);
    key.rate = 96000.0;
    check (tick (503 * ms, true).observedAtNs == 503 * ms && probes == 5);
    key.device = 17;
    check (tick (504 * ms, true).observedAtNs == 504 * ms && probes == 6);
    key.process = 43;
    check (tick (505 * ms, true).observedAtNs == 505 * ms && probes == 7);
    key.wrapper = 1;
    check (tick (506 * ms, true).observedAtNs == 506 * ms && probes == 8);
    cache.beginTick();
    cache.endTick(); // didn't reach diagnostic
    check (tick (507 * ms, false).observedAtNs == 0 && probes == 9);
    check (tick (506 * ms, true).observedAtNs == 0 && probes == 9); // no stale time
    check (tick (508 * ms, true).observedAtNs == 508 * ms && probes == 10);
    check (tick (0, true).observedAtNs == 0 && probes == 10);
    // Asynchronous completion need not have the invocation timestamp.
    check (! currentMacBufferCandidate (tick (510 * ms, true, 511 * ms), 6, 510 * ms));
    check (currentMacBufferCandidate (tick (512 * ms, false), 6, 512 * ms) && probes == 11);
    ++key.prepare;
    const auto observed = tick (650 * ms, true, 650 * ms);
    check (currentMacBufferCandidate (observed, key.prepare, 700 * ms));
    check (! currentMacBufferCandidate (observed, key.prepare, 901 * ms)); // a long local read elapsed
    std::cout << assertions << " assertions of production cache and freshness; no HAL or audio\n";
}
