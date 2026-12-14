#include "u07q/Clock.h"
#include <string>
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
    passive.publish (f, 100, clock, 0);
    if (! passive.read (copy, 101, render) || render != 356 || ! f.same (copy)
        || copy.epoch != 2 || passive.read (copy, 500000101, render)) return 7;
    // A block that lands after the reader took now is fresh, not "future".
    const char* why = "unset";
    if (! passive.read (copy, 99, render, nullptr, &why) || why != nullptr) return 35;
    if (passive.read (copy, 500000101, render, nullptr, &why)
        || std::string (why) != "older than 0.5 s") return 36;
    Passive silent;
    if (silent.read (copy, 101, render, nullptr, &why) || std::string (why) != "never processed") return 37;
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
        ring.publish (f, clock, 100 + i, true, 1000 + i, 88 + i);
    }
    for (Word i = 6; i < 10; ++i)
    {
        if (! ring.take (r) || r.number != i + 1 || r.gap != (i == 6 ? 6 : 0)
            || r.dropped != 6 || r.local != i * 256 || r.length != 256
            || r.worker != 88 + i || r.callback != 100 + i || r.host != 1000 + i || ! r.hasHost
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
    // A ticket is an observation, never a replacement for a render clock.
    std::array<StopProbe, 4> probes {};
    const StoppedOrder::Chain chain { &probes[0], &probes[1], &probes[2], &probes[3] };
    const Format base { 11, 48000, 480, 2, 2, 64 };
    const Word start = 1000000000;
    HostProcessClock stopped {};
    stopped.hasPosition = true;
    stopped.positionSamples = 240000;
    stopped.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
    stopped.auxiliary.source = AuxiliaryClockSource::vst3Continuous;
    StoppedOrder::RelativeSpan span;
    auto check = [&] (unsigned defect) {
        const auto ticket = 100u + defect;
        for (unsigned k = 0; k < probes.size(); ++k)
        {
            probes[k].release();
            auto shape = base;
            shape.epoch += k; // independent, fixed preparation generations
            probes[k].open (ticket, k, shape, start);
        }
        for (unsigned n = 0; n < 52; ++n)
            for (unsigned k = 0; k < probes.size(); ++k)
            {
                auto shape = probes[k].pinned;
                auto observation = stopped;
                Word worker = 73;
                Word tick = start + 1 + n * 10000000 + k * 500;
                if (defect == 1 && k == 2) worker = 74;
                if (defect == 2 && k == 1) tick += 600;
                if (defect == 3 && k == 1 && n == 27)
                    probes[k].publish (shape, tick-1, worker, observation, 0);
                if (defect == 4 && k == 3 && n == 51) continue;
                if (defect == 5 && k == 2) observation.positionSamples += 256;
                if (defect == 6 && k == 0) observation.positionSamples -= 256;
                if (defect == 7 && k == 3 && n == 5) shape.frames = 224;
                if (defect == 8 && k == 0 && n == 12) ++shape.epoch;
                if (defect == 9 && k == 1 && n == 43) observation.playing = true;
                if (defect == 10 && k == 0 && n == 51) observation.hasPosition = false;
                if (defect == 11 && k == 2 && n == 29) worker = 0;
                if (defect == 12 && n == 35) observation.auxiliary.valid = true;
                if (defect == 13 && n >= 20) continue;
                if (defect == 14 && k == 3 && n == 17) worker = 8;
                if (defect == 18) worker = 73 + n % 3; // REAPER moves the chain between callbacks
                if (defect == 19 && k == 0 && n == 40) worker = 75; // one role alone moved
                probes[k].publish (shape, tick, worker, observation, 0);
            }
        for (auto& p : probes) p.close();
        if (defect == 15) probes[2].release();
        if (defect == 16) ++probes[1].rows[18].local;
        if (defect == 17) probes[3].writing.store (true);
        const auto* why = StoppedOrder::check (chain, ticket, start + 520000000, &span);
        probes[3].writing.store (false);
        return why;
    };
    if (check (0) != nullptr) return 14;
    // Even an exact order has no independent origin, route, or peak proof.
    PairedClock unresolved;
    if (nativeClock (stopped, base) || unresolved.observe (false, stopped, base)
        || ! unresolved.fault.load()) return 15;
    for (unsigned defect = 1; defect <= 17; ++defect)
        if (! check (defect)) return static_cast<int> (15 + defect);
    if (check (18) != nullptr) return 33;
    // A worker may move between quartets. Only 51 of 52 intervals closed.
    Word first = 0, limit = 0;
    if (span.ticket != 118 || span.closed != 51 || span.end != 51 * 480
        || ! span.interval (118, 0, first, limit) || first != 0 || limit != 480
        || ! span.interval (118, 50, first, limit) || first != 50 * 480 || limit != span.end)
        return 38;
    if (span.interval (118, 51, first, limit) || first || limit
        || span.interval (100, 0, first, limit)) return 39;
    if (! check (19)) return 34;
    if (span.ticket || span.end || span.closed || span.interval (118, 0, first, limit)) return 40;
    // A transient fault during Prepare must survive later healthy callbacks.
   #if defined (__APPLE__) || defined (_WIN32)
    std::array<Passive, 4> inputs {};
    StoppedOrder::Chain passiveChain {};
    Word serial = 200;
    auto sample = [&] (unsigned role, unsigned at, Word code) {
        ++serial;
        for (unsigned k = 0; k < inputs.size(); ++k)
        {
            auto& probe = inputs[k].study;
            probe.release();
            probe.open (serial, k, base, start);
            passiveChain[k] = &probe;
        }
        for (unsigned n = 0; n < 52; ++n)
            for (unsigned k = 0; k < inputs.size(); ++k)
                inputs[k].publish (base, start + 1 + n * 10000000 + k * 500, stopped,
                                   k == role && n == at ? code : 0);
        for (auto& p : inputs) p.study.close();
        return StoppedOrder::check (passiveChain, serial, start + 520000000, &span);
    };
    for (unsigned role = 0; role < 4; ++role)
        for (unsigned at : { 0u, 25u, 51u })
            for (Word code = 11; code <= 16; ++code)
            {
                if (! sample (role, at, code) || span.ticket || span.closed || span.end) return 41;
                if (sample (role, at, 0) || span.ticket != serial || span.closed != 51) return 42;
            }
   #endif
    return 0;
}
