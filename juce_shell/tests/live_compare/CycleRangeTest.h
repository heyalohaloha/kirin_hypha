#pragma once

// Cycle on while the position is outside the range: playback there is linear and every comparison
// works, as with Cycle off. Included by RunOriginCycleTest.h after CycleHost.
namespace hypha::tests
{
inline void verifyPlaybackOutsideRange()
{
    const auto require = [] (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); };
    for (const auto basis : { live_compare::ClockBasis::audioUnitRender, live_compare::ClockBasis::vst3Continuous })
        for (const std::int64_t from : { std::int64_t { 24000 }, std::int64_t { 29000 } }) // at and past the end
        {
            CycleHost host (512); host.basis = basis; host.run (8); host.start (from); host.run (600);
            require (host.wrong == 0 && host.accepted > 540, "playback at or after the range end is linear");
            if (basis == live_compare::ClockBasis::audioUnitRender)
                require (host.paired > 540, "the difference works outside the range");
        }
    {
        // Already playing before the range, the start not seen: linear proof now, the same K inside.
        CycleHost host (4096); host.start (-96000); host.run (100);
        require (host.wrong == 0 && host.accepted > 40, "playback before the range is linear");
        host.count(); host.run (700); // into the range and round it
        require (host.wrong == 0 && host.accepted == 700, "entering the range keeps the proven distance");
    }
    {
        // A host that plays on across the end inside one block, without wrapping.
        CycleHost host (512); host.noWrap = true; host.run (8); host.start (24000 - 100); host.run (400);
        require (host.wrong == 0 && host.accepted > 320, "crossing the end without a wrap is linear");
    }
    {
        live_compare::CycleRangeGate gate;
        live_compare::LoopContext loop { true, true, 1.0 - 1.0 / 15360.0, 0, 1, 120 };
        require (gate.apply (loop, true).active, "the last block of the range is the loop's");
        loop.ppq = -1.0 / 15360.0; require (gate.apply (loop, true).active, "a rounded wrap stays in the loop");
        loop.ppq = 0.7; (void) gate.apply (loop, true);
        loop.ppq = -0.25; require (gate.apply (loop, true).active, "a host's wrap tail before the start stays in the loop");
        loop.ppq = -0.2; require (gate.apply (loop, true).active, "the tail plays on up to the start");
        loop.ppq = 1.5; require (! gate.apply (loop, true).active, "past the end is linear");
        loop.ppq = -0.25; require (! gate.apply (loop, true).active, "before a range not yet entered is linear");
        require (gate.apply (loop, false).active, "a stopped report is left as the host gave it");
        loop.ppq = 0.5; require (gate.apply (loop, true).active, "inside the range again");
        auto off = loop; off.active = false; off.ppq = 0.6; (void) gate.apply (off, true);
        auto later = loop; later.start = 4; later.end = 5; later.ppq = 0.7;
        require (! gate.apply (later, true).active, "a range set further on has not been entered");
        later.ppq = 4.5; require (gate.apply (later, true).active, "playback reaches the new range");
        auto moved = later; moved.start = 8; moved.end = 9; moved.ppq = 4.6;
        require (! gate.apply (moved, true).active, "a range moved while playing has not been entered either");
        moved.ppq = 8.5; (void) gate.apply (moved, true); moved.ppq = 5.0;
        require (! gate.apply (moved, true).active, "a seek well before the range plays linearly up to it");
        live_compare::LoopContext bars { true, true, 20.0, 16, 32, 120 };
        require (gate.apply (bars, true).active, "inside four bars");
        bars.ppq = 15.9; require (! gate.apply (bars, true).active, "a seek to just before the range has left it");
        bars.ppq = 15.95; require (! gate.apply (bars, true).active, "and is linear until the range is reached");
        bars.ppq = 16.0; require (gate.apply (bars, true).active, "where the loop begins");
        bars.ppq = 31.98; (void) gate.apply (bars, true); bars.ppq = 15.99;
        require (gate.apply (bars, true).active, "a wrap that comes back a little before the start is one");
    }
}

// Studio Pro's AU, Cycle switched on when less than the delay is left before its end: PRE is past the wrap while
// POST still plays the tail that lies before the anchor. PRE stays audible through it and every later wrap.
inline void verifyCycleSwitchedOnNearItsEnd()
{
    const auto require = [] (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); };
    for (const auto laps : { CycleHost::Laps::exact, CycleHost::Laps::roundedUp, CycleHost::Laps::roundedDown })
        for (const int base : { 0, 48000 })
            for (const int start : { 0, 100 })
                for (const int on : { 76, 80, 84, 88 })
                {
                    CycleHost host (4096); host.base = base; host.range (23414.634, laps); host.studioTail = true;
                    host.cycle = false; host.run (8); host.start (start); host.run (on);
                    host.cycle = true; host.count(); host.run (400);
                    require (host.wrong == 0 && host.waited == 0, "a cycle switched on near its end keeps PRE");
                }
}
}
