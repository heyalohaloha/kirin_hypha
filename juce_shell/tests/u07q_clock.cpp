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

    // Reproduce block shapes, not Windows audio. Native/pacing and the
    // operator's setting are independent from the paired-route pilot.
    for (const auto frames : { 528u, 480u }) // Studio Pro / Sonar, Cubase, respectively
    {
        const auto check = [&] (int mode, bool hasHostNs, Word hostStep, Word wallStep,
                                const auto& alter)
        {
            Passive window;
            HostProcessClock timed;
            Format trial { 21, 48000, frames, 2, 2, 32 };
            for (Word i = 0; i != 20; ++i)
            {
                timed.positionSamples = 700;
                timed.hasPosition = true;
                timed.auxiliary = { static_cast<std::int64_t> (500 + i * frames), AuxiliaryClockSource::vst3Continuous, true };
                timed.vst3BlockTiming = { mode, 500 + i * hostStep, hasHostNs };
                alter (i, timed, trial);
                window.publish (trial, 1000 + i * wallStep, timed, ! timed.playing);
            }
            CadenceWindow facts {};
            if (! window.read (copy, 1001 + 19 * wallStep, render, nullptr, &facts))
                return CadenceWindow {};
            return facts;
        };
        using V = CadenceWindow::Verdict;
        const auto idle = [] (Word, HostProcessClock&, Format&) {};
        const auto ns = Word (frames) * 1000000000 / 48000;
        const auto observed = check (0, false, ns, ns, idle);
        if (observed.compare (frames, frames, 48000) != V::matching
            || observed.compare (512, frames, 48000) != V::wrongBuffer) return 9;
        if (check (0, false, ns, ns / 2, idle).compare (frames, frames, 48000) != V::notPaced) return 10;
        if (check (1, false, ns, ns, idle).compare (frames, frames, 48000) != V::waiting) return 11;
        const auto prefetched = check (1, true, ns, ns / 10, idle);
        if (! prefetched.prefetch || prefetched.compare (frames, frames, 48000) != V::matching) return 12;
        if (check (1, true, 0, ns, idle).compare (frames, frames, 48000) != V::waiting) return 13;
        if (check (2, true, ns, ns, idle).compare (frames, frames, 48000) != V::waiting) return 14;
        const auto wrongClock = [] (Word i, HostProcessClock& c, Format&) { if (i == 19) c.auxiliary.valid = false; };
        const auto seek = [] (Word i, HostProcessClock& c, Format&) { if (i == 19) ++c.positionSamples; };
        const auto playing = [] (Word i, HostProcessClock& c, Format&) { if (i == 19) c.playing = true; };
        const auto reprepare = [] (Word i, HostProcessClock&, Format& f) { if (i == 19) ++f.epoch; };
        if (check (1, true, ns, ns, wrongClock).compare (frames, frames, 48000) != V::waiting
            || check (1, true, ns, ns, seek).compare (frames, frames, 48000) != V::waiting
            || check (0, false, ns, ns, playing).compare (frames, frames, 48000) != V::waiting
            || check (0, false, ns, ns, reprepare).compare (frames, frames, 48000) != V::waiting) return 15;
    }
    // N1871 passive facts are from the same sequence; no fabricated clock.
    for (std::uint8_t wrapper : { 1u, 2u, 3u })
    {
        Passive passive;
        Format fmt { 2, 48000, 256, wrapper, 2, 32 }, observed;
        HostProcessClock raw;
        raw.hasPosition = true;
        raw.positionSamples = 17;
        raw.vst3BlockTiming = { 0, 0, false };
        raw.auxiliary.source = wrapper == 1 ? AuxiliaryClockSource::audioUnitRender
                              : wrapper == 2 ? AuxiliaryClockSource::vst3Continuous
                                             : AuxiliaryClockSource::aaxEngine;
        raw.auxiliary.valid = true;
        const Word begin = 10000000, step = Word (256) * 1000000000 / 48000;
        for (Word i=0; i<8; ++i)
        {
            raw.auxiliary.samples = static_cast<std::int64_t> (1024 + 256*i);
            passive.publish (fmt, begin+step*i, raw, true);
        }
        PassiveObservation evidence;
        CadenceWindow window;
        Word render = 0;
        if (! passive.read (observed, begin+step*7+1, render, nullptr, &window, &evidence)
            || evidence.callbackNs != begin+step*7 || evidence.render != 1024+256*7
            || window.callbacks != 8 || window.samples != 7*256) return 16;
        raw.auxiliary.valid = false;
        passive.publish (fmt, begin+step*8, raw, false);
        if (! passive.read (observed, begin+step*8+1, render, nullptr, &window, &evidence)
            || evidence.render != UINT64_MAX || window.callbacks != 0) return 17;
    }
    return 0;
}
