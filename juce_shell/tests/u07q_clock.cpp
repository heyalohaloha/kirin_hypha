#include "u07q/Clock.h"
using namespace hypha;
using namespace hypha::u07q;
int main()
{
    Format f { 2, 48000, 256, 2, 2, 64 }, copy;
    HostProcessClock clock;
    clock.hasPosition = true;
    if (nativeClock (clock, f)) return 1;
    clock.auxiliary = { 100, AuxiliaryClockSource::audioUnitRender, true };
    if (nativeClock (clock, f)) return 2;
    clock.auxiliary.source = AuxiliaryClockSource::vst3Continuous;
    PairedClock pair;
    if (! pair.observe (false, clock, f) || ! pair.observe (true, clock, f)) return 3;
    clock.auxiliary.samples += 256;
    if (! pair.observe (false, clock, f)) return 4;
    ++clock.auxiliary.samples;
    if (pair.observe (true, clock, f) || ! pair.fault.load()) return 5;
    --clock.auxiliary.samples;
    if (pair.observe (true, clock, f)) return 6;
    Passive passive;
    Word render = 0;
    passive.publish (f, 100, clock);
    if (! passive.read (copy, 101, render) || render != 356 || ! f.same (copy)
        || copy.epoch != 2 || passive.read (copy, 500000101, render)) return 7;
    clock.auxiliary.samples = INT64_MAX;
    if (nativeClock (clock, f)) return 8;
    // REAPERD: no reader during a burst. Verify the surviving suffix,
    // exact overrun count and cumulative frames including the missing records.
    ClockRing<4> ring;
    ClockRing<4>::Row r {};
    if (ring.take (r)) return 9;
    clock.playing = true;
    for (Word i = 0; i < 10; ++i)
    {
        clock.positionSamples = 4096 + static_cast<std::int64_t> (i * 256);
        ring.publish (f, clock, 100 + i, true, 1000 + i);
    }
    for (Word i = 6; i < 10; ++i)
    {
        if (! ring.take (r) || r.number != i + 1 || r.gap != (i == 6 ? 6 : 0)
            || r.dropped != 6 || r.local != i * 256 || r.length != 256
            || r.callback != 100 + i || r.host != 1000 + i || ! r.hasHost
            || r.project != 4096 + static_cast<std::int64_t> (i * 256)
            || ! r.hasPosition || ! r.playing || r.rate != 48000 || r.epoch != 2) return 10;
    }
    if (ring.take (r)) return 11;
    clock.hasPosition = false;
    clock.playing = false;
    f.frames = 128;
    f.epoch = 3;
    for (Word i = 0; i < 5; ++i) ring.publish (f, clock, 200 + i, false, 999);
    if (! ring.take (r) || r.gap != 1 || r.dropped != 7 || r.number != 12
        || r.local != 2688 || r.length != 128 || r.epoch != 3 || r.hasPosition
        || r.project != 0 || r.playing || r.hasHost || r.host != 0) return 12;
    // Catch up during live overwrite. Previously consumed rows do not count as lost.
    for (Word i = 0; i < 4; ++i) ring.publish (f, clock, 300 + i, false, 0);
    if (! ring.take (r) || r.number != 16 || r.gap != 3 || r.dropped != 10) return 13;
    return 0;
}
