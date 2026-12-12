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
    return 0;
}
