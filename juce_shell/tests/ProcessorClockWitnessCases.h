#pragma once
#include "StoppedMeasurementScope.h"

// Native AU sources must separately prove stopped transport, fixed project position and render time.
void verifyStoppedAuBlockedClockStates()
{
    using namespace hypha::signal_product;
    using State = PassiveObservation::ReadState;
    const Word at = 1000000000;
    NativeBlockFacts valid {};
    valid.tick = at; valid.prepare = 19; valid.wrapper = 1; valid.rate = 48000;
    valid.channels = 2; valid.frames = 480; valid.precision = 32;
    valid.positionValid = 1; valid.position = 103040; valid.source = 2; valid.render = 4096;
    valid.transport = 1; valid.recording = 1;
    HostEvidence got {};
    State reason {};
    PassiveObservation ready;
    auto check = [&] (const auto& seen, Word tick, bool allowed, State wanted) {
        require (seen.read (got, tick, &reason) == allowed && reason == wanted, "exact stopped-AU readiness reason");
    };
    check (ready, at, false, State::noRecentCallback);
    ready.observeNativeBlock (valid);
    check (ready, at, false, State::gathering);
    auto second = valid;
    second.tick += 10000000; second.render += second.frames;
    ready.observeNativeBlock (second);
    check (ready, second.tick, true, State::fresh);
    check (ready, second.tick + 100000000, false, State::noRecentCallback);
    auto rejects = [&] (auto mutate, State expected) {
        PassiveObservation negative;
        auto block = valid; mutate (block);
        negative.observeNativeBlock (block);
        check (negative, block.tick, false, expected);
    };
    rejects ([] (auto& f) { f.transport = 2; }, State::playing);
    rejects ([] (auto& f) { f.transport = 0; }, State::transport);
    rejects ([] (auto& f) { f.positionValid = 0; }, State::projectPosition);
    rejects ([] (auto& f) { f.source = 0; }, State::gathering);
    rejects ([] (auto& f) { f.wrapper = 3; f.source = 0; }, State::renderClock); // only AAX must stamp it
    rejects ([] (auto& f) { f.render = -1; }, State::renderClock);
    rejects ([] (auto& f) { f.bypass = 1; }, State::recordingOrBypass);
    rejects ([] (auto& f) { f.offline = 1; }, State::offlineRender);
    {
        auto render = valid;
        render.offline = 1;
        PassiveObservation transit;
        transit.observeNativeBlock (render);
        check (transit, render.tick, false, State::offlineRender);
        check (transit, render.tick + 100000000, false, State::noRecentCallback);
        auto fresh = valid;
        fresh.tick += 110000000;
        transit.observeNativeBlock (fresh);
        check (transit, fresh.tick, false, State::gathering);
        fresh.tick += 10000000; fresh.render += fresh.frames;
        transit.observeNativeBlock (fresh);
        check (transit, fresh.tick, true, State::fresh);
    }
    rejects ([] (auto& f) { f.busy = 1; }, State::output);
    rejects ([] (auto& f) { f.channels = 6; }, State::format);
    ++second.position;
    second.tick += 10000000; second.render += second.frames;
    ready.observeNativeBlock (second);
    check (ready, second.tick, false, State::gathering);
    for (const bool reprepare : { false, true })
    {
        PassiveObservation changed;
        auto block = valid;
        changed.observeNativeBlock (block);
        block.tick += 10000000; block.render += block.frames;
        changed.observeNativeBlock (block);
        check (changed, block.tick, true, State::fresh);
        const auto oldEpoch = got.clockEpoch;
        block.tick += 10000000; block.render += block.frames;
        if (reprepare) ++block.prepare; else block.frames = 960;
        changed.observeNativeBlock (block);
        check (changed, block.tick, false, State::formatTransition);
        require (got.clockEpoch != oldEpoch, "a changed generation cannot use the old admission");
        check (changed, block.tick + 100000000, false, State::noRecentCallback);
        block.tick += 20000000; block.render += block.frames;
        changed.observeNativeBlock (block);
        check (changed, block.tick, true, State::fresh);
    }
    // Host-observation only: a Low Latency route may temporarily bypass an
    // insert, then a Freeze/Bounce may make it non-realtime before the new
    // processing buffer arrives. The host options themselves are not read.
    {
        PassiveObservation transit;
        auto block = valid;
        transit.observeNativeBlock (block);
        block.tick += 10'000'000; block.render += block.frames;
        transit.observeNativeBlock (block);
        check (transit, block.tick, true, State::fresh);
        const auto originalEpoch = got.clockEpoch;
        block.tick += 10'000'000; block.render += block.frames; block.bypass = 1;
        transit.observeNativeBlock (block);
        check (transit, block.tick, false, State::recordingOrBypass);
        block.tick += 10'000'000; block.render += block.frames; block.bypass = 0; block.offline = 1;
        transit.observeNativeBlock (block);
        check (transit, block.tick, false, State::offlineRender);
        block.tick += 20'000'000; block.render += block.frames;
        block.offline = 0; ++block.prepare; block.frames = 960;
        transit.observeNativeBlock (block);
        require (! transit.read (got, block.tick),
                 "after bypass/offline/re-prepare the first live stopped block cannot restore the old admission");
        block.tick += 20'000'000; block.render += block.frames;
        transit.observeNativeBlock (block);
        check (transit, block.tick, true, State::fresh);
        require (got.prepare == block.prepare && got.frames == 960 && got.clockEpoch != originalEpoch,
                 "only the present AU geometry comes back, not a previous Device/Pair authorization");
    }
    {
        PassiveObservation varying;
        auto block = valid; block.wrapper = 2; block.source = 1;
        varying.observeNativeBlock (block);
        block.tick += 10'000'000; block.render += block.frames; block.frames = 240;
        varying.observeNativeBlock (block);
        check (varying, block.tick, false, State::formatTransition);
        block.tick += 5'000'000; block.render += block.frames; block.frames = 480;
        varying.observeNativeBlock (block);
        check (varying, block.tick, false, State::variableVstQuantum);
        block.tick += 10'000'000; block.render += block.frames;
        varying.observeNativeBlock (block);
        check (varying, block.tick, true, State::fresh);
    }
    // 12-18 Studio Pro 8 VST3 stopped showed only "not ready": VST3 and AAX now name the same first obstruction.
    auto vst3 = valid; vst3.wrapper = 2; vst3.source = 0; vst3.render = -1; // a relative stopped clock is not a render fault
    PassiveObservation relative; relative.observeNativeBlock (vst3);
    check (relative, vst3.tick, false, State::gathering);
    for (auto [mutate, expected] : { std::pair<void (*) (NativeBlockFacts&), State> { [] (NativeBlockFacts& f) { f.transport = 2; }, State::playing },
                                     { [] (NativeBlockFacts& f) { f.positionValid = 0; }, State::projectPosition },
                                     { [] (NativeBlockFacts& f) { f.bypass = 1; }, State::recordingOrBypass } })
    {
        for (const std::uint8_t wrapper : { std::uint8_t (2), std::uint8_t (3) })
        {
            PassiveObservation negative;
            auto block = wrapper == 2 ? vst3 : valid; block.wrapper = wrapper; block.source = wrapper == 2 ? 0 : 3;
            mutate (block); negative.observeNativeBlock (block);
            check (negative, block.tick, false, expected);
        }
    }
}

// 12-18 Studio Pro 8 (macOS VST3) stopped: continuous time flagged valid but held at the project
// position (TSV of 2846 blocks, render == position every block). From the second such block the
// stopped VST3 has no auxiliary clock, i.e. the relative path. Every other clock stays.
void verifyHeldVst3ContinuousClock()
{
    struct Head final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p; p.setIsPlaying (playing); p.setTimeInSamples (position);
            p.setKirinAuxiliaryClockSource (source); p.setKirinAuxiliaryClockSamples (continuous);
            return p;
        }
        bool playing = false; std::int64_t position = 330000, continuous = 330000; int source = 1;
    } head;
    for (const auto wrapper : { juce::AudioProcessor::wrapperType_VST3, juce::AudioProcessor::wrapperType_AudioUnit })
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
        auto owner = std::make_unique<Processor> (Processor::Role::Pre); auto& processor = *owner;
        processor.setPlayHead (&head);
        const bool vst3 = wrapper == juce::AudioProcessor::wrapperType_VST3;
        const auto read = [&] { return LiveTimingFixtureAccess::hostProcessClock (processor).auxiliary; };
        head.source = vst3 ? 1 : 2; head.playing = false; head.position = head.continuous = 330000;
        require (read().valid, "the first stopped block cannot tell a held clock yet");
        for (int n = 0; n < 3; ++n)
        {
            const auto a = read();
            require (a.valid == ! vst3 && (! vst3 || (a.source == hypha::AuxiliaryClockSource::vst3Continuous && a.samples == 0)),
                     "a VST3 continuous time repeating the stopped position is not a render clock");
        }
        // Cubase: an advancing stopped clock. A flush call: a repeat away from the position. Playing.
        for (int n = 0; n < 3; ++n) { head.continuous = 1000000 + n * 2048; require (read().valid, "advancing stopped clock kept"); }
        for (int n = 0; n < 3; ++n) { head.continuous = 7000000; require (read().valid, "a repeat away from the position is kept"); }
        head.playing = true; head.continuous = head.position;
        for (int n = 0; n < 3; ++n) require (read().valid, "playing keeps the host clock");
        head.playing = false;
        require (read().valid, "after playing, one stopped block before a held clock is known");
        require (read().valid == ! vst3, "the held stopped clock is noticed again on the second block");
        // A legitimate first position of -1 (pre-roll) is not a previous block.
        head.position = head.continuous = -1; head.playing = true; read(); head.playing = false;
        require (read().valid, "a first stopped position of -1 is not taken as already held");
        require (read().valid == ! vst3, "a held -1 is noticed on the second block");
        // A block without a host position in between: only the immediately preceding block vouches.
        processor.setPlayHead (nullptr); read(); processor.setPlayHead (&head);
        require (read().valid, "after a block without position, the held clock is not carried over");
        require (read().valid == ! vst3, "and is noticed again on the next block");
        processor.setPlayHead (nullptr);
    }
}

// Included in unnamed namespace / processor_wall_clock_test.cpp.
// A stopped observer has no common timeline with the pair. An actual
// hit must still stop the ladder, including in between two service polls.
void verifyPositiveOnlyWitness()
{
    using namespace hypha::signal_product;
    using O = WitnessObservation;
    WitnessBank bank;
    WitnessBank::Group group;
    group.relative = true;
    NativeBlockFacts f {};
    f.tick = 1000000000; f.prepare = 19; f.positionValid = 1; f.position = 4096;
    f.frames = 480; f.rate = 48000; f.channels = 2; f.wrapper = 2; f.precision = 32;
    f.transport = 1; f.recording = 1;
    require (bank.current (group, f.tick) == O::unobserved, "no registered witness");
    const WitnessBank::Key key { bank.install (9), 9 };
    group.master = true;
    group.observed.push_back (key);
    const auto feed = [&] (O input) {
        f.tick += 10000000;
        bank.observe (key, f, input);
    };
    feed (O::heard);
    require (bank.current (group, f.tick) == O::heard, "positive before pinning");
    for (int i = 0; i < 11; ++i) feed (O::quiet);
    require (group.expected() == O::unsynchronised && bank.current (group, f.tick) == group.expected()
             && bank.observation (group, 0, 480, f.tick) == O::invalid,
             "neither silence nor absence; no evidence without pinning");
    require (bank.pin (group) && bank.observation (group, 0, 480, f.tick) == O::unsynchronised,
             "fresh pinned observer permits review but never proves silence");
    auto absolute = group;
    absolute.relative = false;
    require (bank.current (absolute, f.tick) == O::invalid
             && bank.observation (absolute, 0, 480, f.tick) == O::invalid,
             "a relative input cannot satisfy a native witness");
    feed (O::heard);
    for (int i = 0; i < 11; ++i) feed (O::quiet);
    require (bank.current (group, f.tick) == O::heard
             && bank.current (group, f.tick + 100000000) == O::heard
             && bank.observation (group, 480, 960, f.tick) == O::heard && ! bank.pin (group),
             "a positive after pinning survives later quiet blocks");
    group.epochs = {};
    require (bank.pin (group) && bank.current (group, f.tick + 100000000) == O::invalid,
             "a stale input cannot be mistaken for no observer");
    f.tick += 90000000;
    feed (O::quiet);
    require (bank.current (group, f.tick) == O::invalid, "a gap invalidates the old command");
    group.epochs = {};
    require (bank.pin (group), "new observation pins a new interval");
    ++f.prepare;
    feed (O::quiet);
    require (bank.current (group, f.tick) == O::invalid, "reject a changed preparation");
    group.epochs = {};
    require (bank.pin (group), "pin after preparation");
    f.frames *= 2;
    feed (O::quiet);
    require (bank.current (group, f.tick) == O::invalid, "changed block shape invalidates a pin");
    group.epochs = {};
    require (bank.pin (group), "pin after shape change");
    f.tick -= 10000000;
    feed (O::quiet);
    require (bank.current (group, f.tick) == O::invalid, "a duplicate tick invalidates a pin");
    bank.remove (key);
    require (bank.current (group, f.tick) == O::invalid, "removed is not absent");
}
// The stopped pair window proves order and a relative sample count only. It cannot be used as a VST3 continuous stamp, even after half a second.
void verifyPairRelativeClock()
{
    using namespace hypha::signal_product;
    using State = StoppedPairWindow::State;
    PreparedRun run {};
    run.preparation = 31; run.pair.generation = 77; run.pair.clock = 81;
    run.pair.plan = 23; run.pair.run = 37; run.pair.take = 42;
    run.pair.post.post = 1;
    for (auto* endpoint : { &run.pair.pre, &run.pair.post })
    {
        auto& h = endpoint->host;
        h.prepare = endpoint->post ? 19 : 17;
        h.clockEpoch = endpoint->post ? 23 : 29;
        h.clockSource = KIRIN_HYPHA_CLOCK_STOPPED_PAIR;
        h.rate = 48000; h.frames = 480; h.precision = 32; h.channels = 2; h.wrapper = 2;
    }
    const auto block = [] (Word turn, bool post, Word period = 10000000) {
        NativeBlockFacts f {};
        f.tick = 1000000000 + turn * period + (post ? 1000 : 0);
        f.prepare = post ? 19 : 17;
        f.position = 3072; f.positionValid = 1;
        f.rate = 48000; f.frames = 480; f.channels = 2; f.wrapper = 2; f.precision = 32;
        f.transport = 1; f.recording = 1;
        f.render = post ? 914 : -189; // meaningless, must not become a position
        return f;
    };
#include "ProcessorClockTurnCase.inc"
    StoppedPairWindow window (run);
    for (Word n = 0; n < 54; ++n)
    {
        const auto worker = 17 + (n % 2);
        const auto a = turn (window, false, block (n, false), worker);
        const auto z = turn (window, true, block (n, true), worker);
        require (a.state == (n < 51 ? State::gathering : State::relative)
                 && a.state == z.state && a.offset == n * 480 && a.offset == z.offset,
                 "both sides close the same stopped interval, with one worker per turn");
    }
    // Short elapsed time or too few complete frames cannot independently qualify.
    for (const Word period : { 5000000u, 20000000u })
    {
        StoppedPairWindow shortRun (run);
        const Word count = period == 5000000 ? 60 : 30;
        for (Word n = 0; n < count; ++n)
            for (bool post : { false, true })
                require (turn (shortRun, post, block (n, post, period), 1).state == State::gathering,
                         "both elapsed time and sample count required");
    }
    auto moved = block (54, false);
    ++moved.position;
    require (turn (window, false, moved, 1).state == State::unknown && window.failed()
             && window.push (false, block (54, false), 1).state == State::unknown,
             "seek rejects the whole generation, even on return");
    const auto rejects = [&] (auto edit) {
        StoppedPairWindow bad (run);
        auto f = block (0, true);
        edit (f);
        require (turn (bad, false, block (0, false), 7).state == State::gathering
                 && bad.push (true, f, 7).state == State::unknown && bad.failed(),
                 "reject invalid POST before closing the PRE interval");
    };
    rejects ([] (auto& f) { ++f.position; });
    rejects ([] (auto& f) { f.positionValid = 0; });
    rejects ([] (auto& f) { ++f.prepare; });
    rejects ([] (auto& f) { f.transport = 0; });
    rejects ([] (auto& f) { f.transport = 2; });
    rejects ([] (auto& f) { f.recording = 2; });
    rejects ([] (auto& f) { f.recording = 0; });
    rejects ([] (auto& f) { f.offline = 1; });
    rejects ([] (auto& f) { f.bypass = 1; });
    rejects ([] (auto& f) { f.busy = 1; });
    rejects ([] (auto& f) { f.source = 1; });
    rejects ([] (auto& f) { --f.frames; });
    rejects ([] (auto& f) { --f.rate; });
    rejects ([] (auto& f) { --f.channels; });
    rejects ([] (auto& f) { f.precision = 64; });
    rejects ([] (auto& f) { f.wrapper = 1; });
    rejects ([] (auto& f) { f.tick -= 1000; });
    rejects ([] (auto& f) { f.tick += 99999000; });
    StoppedPairWindow late (run), other (run), twice (run), reversed (run);
    require (reversed.push (true, block (0, true), 1).state == State::unknown,
             "POST cannot open a stopped interval");
    require (turn (twice, false, block (0, false), 1).state == State::gathering
             && turn (twice, false, block (1, false), 1).state == State::unknown,
             "second PRE cannot cover an omitted POST");
    require (turn (other, false, block (0, false), 1).state == State::gathering
             && turn (other, true, block (0, true), 2).state == State::gathering && ! other.failed(),
             "a worker change inside the pair keeps the finished order");
    require (turn (late, false, block (0, false), 1).state == State::gathering
             && turn (late, true, block (0, true), 1).state == State::gathering
             && turn (late, false, block (10, false), 1).state == State::unknown,
             "a 100 ms gap for either role is terminal");
#include "ProcessorClockWitnessLateMismatchCase.inc"
    ProductRenderClock authority (run);
    hypha::HostProcessClock host;
    host.positionSamples = 3072; host.hasPosition = true;
    host.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
    hypha::signal_measure::NativeRenderAuthority::Facts facts;
    require (! authority.observe (false, host, facts) && ! authority.observe (true, host, facts)
             && ! facts.source && ! facts.clockId, "relative counts do not impersonate native stamps");
    PassiveObservation passivePre;
    HostEvidence evidence;
    for (Word n = 0; n < 54; ++n)
    {
        for (bool post : { false, true })
        {
            const auto f = block (n, post);
            if (! post)
            {
                require (passivePre.observeNativeBlock (f) == (n >= 50)
                         && passivePre.read (evidence, f.tick) == (n >= 50),
                         "the initial stopped role must observe half a second");
                if (n >= 50)
                    require (evidence.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR && evidence.clockEpoch,
                             "only a new generation may propose a pair-relative window");
            }
            require (take (authority, post, f) && authority.gathering (post) == (n < 51),
                     "the pair independently establishes both halves");
            // CPU is read on this clock: the host's own number (here nonsense) never reaches it.
            const auto timed = authority.onTakeClock (post, f);
            require (n < 51 ? ! timed.source
                            : timed.source == KIRIN_HYPHA_CLOCK_STOPPED_PAIR
                                  && timed.render == static_cast<std::int64_t> (n * 480)
                                  && timed.tick == f.tick && timed.position == f.position && timed.frames == f.frames,
                     "both sides time the block the pair counted");
            require (authority.observe (post, host, facts) == (n >= 51),
                     "an incomplete window cannot supply a relative position");
            if (n >= 51)
                require (facts.source == KIRIN_HYPHA_CLOCK_STOPPED_PAIR
                         && facts.position == static_cast<std::int64_t> (n * 480)
                         && facts.clockId == run.pair.clock && facts.epoch == run.preparation
                         && ! authority.observe (post, host, facts), "one pair receipt per callback");
        }
    }
    auto next = run;
    ++next.pair.run; ++next.pair.take;
    ProductRenderClock successor (next, authority.stoppedWindow());
    for (bool post : { false, true })
        require (take (successor, post, block (54, post)) && successor.observe (post, host, facts)
                 && facts.position == 54 * 480 && facts.source == KIRIN_HYPHA_CLOCK_STOPPED_PAIR,
                 "an adjacent stage cannot rewind the pair coordinate");
    auto changed = block (55, false);
    ++changed.position;
    require (! passivePre.observeNativeBlock (changed) && ! passivePre.read (evidence, changed.tick)
             && ! take (successor, false, changed) && ! successor.observe (false, host, facts)
             && ! take (authority, false, block (56, false)),
             "position change revokes the shared window across successors");
#include "ProcessorClockTakeHandoverCase.inc"
    run.pair.pre.host.clockSource = run.pair.post.host.clockSource = 1;
    StoppedPairWindow legacy (run);
    require (legacy.push (false, block (0, false), 1).state == State::unknown,
             "losing a native stamp cannot convert an in-flight native preparation");
    ProductRenderClock nativeClock (run);
    host.auxiliary = { 48000, hypha::AuxiliaryClockSource::vst3Continuous, true };
    for (bool post : { false, true })
    {
        auto native = block (0, post);
        native.source = 1;
        native.render = host.auxiliary.samples;
        require (take (nativeClock, post, native) && nativeClock.observe (post, host, facts)
                 && facts.source == KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE
                 && facts.position == host.auxiliary.samples && facts.clockId == run.pair.clock
                 && facts.epoch == run.preparation, "continuous stamps keep their native provenance");
    }
    require (! take (nativeClock, false, block (1, false)) && ! nativeClock.observe (false, host, facts),
             "disappearance of continuous samples revokes PRE even on a stable playhead");
}
// Synthetic stopped-transport/clock boundary only, not physical output or a real export.
void verifyProductPostFaultClockSequence()
{
    using namespace hypha::signal_product;
    using Facts = hypha::signal_measure::NativeRenderAuthority::Facts;
    enum class Fault { offline, realtimePlayback, recording, buffer };
    PreparedRun run {};
    run.preparation = 31; run.pair.clock = 81;
    run.pair.post.post = 1;
    for (auto* endpoint : { &run.pair.pre, &run.pair.post })
    {
        auto& h = endpoint->host;
        h.prepare = 17; h.clockSource = 1;
        h.rate = 48000; h.frames = 480; h.precision = 32; h.channels = 2; h.wrapper = 2;
    }
    auto block = [] (Word step, bool post, std::int64_t render) {
        NativeBlockFacts f {};
        f.tick = 1000000000 + step * 10000000 + (post ? 1000 : 0);
        f.prepare = 17; f.rate = 48000; f.frames = 480;
        f.channels = 2; f.precision = 32; f.wrapper = 2;
        f.positionValid = 1; f.position = 3072;
        f.source = 1; f.render = render; f.transport = 1; f.recording = 1;
        return f;
    };
    auto host = [] (const NativeBlockFacts& f) {
        hypha::HostProcessClock h {};
        h.hasPosition = true; h.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
        h.positionSamples = f.position; h.playing = f.transport == 2;
        h.auxiliary = { f.render, hypha::AuxiliaryClockSource::vst3Continuous, true };
        return h;
    };
    for (auto why : { Fault::offline, Fault::realtimePlayback, Fault::recording, Fault::buffer })
    {
        ProductRenderClock clock (run), stillPlaying (run);
        auto f = block (0, false, 0);
        Facts facts {};
        f.transport = 2;
        require (! stillPlaying.accept (false, f), "playing cannot prepare or arm a SIGNAL route");
        for (Word n = 1; n < 3; ++n)
        {
            const auto first = block (n, false, 480 * (n - 1));
            const auto last = block (n, true, first.render);
            require (clock.accept (false, first) && clock.accept (true, last)
                     && clock.observe (true, host (last), facts)
                     && facts.epoch == run.preparation, "known fresh both-role stopped precondition");
        }
        f = block (3, true, 960);
        switch (why)
        {
            // Fault injection: the real wrapper early-revokes instead of forwarding offline here.
            case Fault::offline: f.offline = 1; break;
            case Fault::realtimePlayback: f.transport = 2; break;
            case Fault::recording: f.transport = 2; f.recording = 2; break;
            case Fault::buffer: f.frames = 256; f.prepare = 23; break;
        }
        require (! clock.accept (true, f), "interruption revokes the old admission");
        facts = {};
        clock.observe (true, host (f), facts);
        require ((facts.source != 0) == (why == Fault::realtimePlayback),
                 "playing native continuity can be drain-only; other interruptions cannot inherit the old clock");
        auto stopped = block (5, true, 8000); // deliberate terminal gap: no bridging
        if (why == Fault::buffer) { stopped.frames = 256; stopped.prepare = 23; }
        facts = {};
        require (! clock.accept (true, stopped), "stop never re-arms old product action");
        clock.observe (true, host (stopped), facts);
        require (! facts.source, "the first post-gap quiet callback is not a continued clock");
        stopped.tick += 10000000; stopped.render += stopped.frames;
        require (! clock.accept (true, stopped), "new POST proof remains release-only");
        facts = {};
        require (clock.observe (true, host (stopped), facts)
                 && facts.source == KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE
                 && facts.epoch == stopped.prepare, "only fresh adjacent, valid stopped POST can offer a new clock");
        facts = {};
        require (! clock.observe (false, host (stopped), facts), "old PRE still cannot emit");
    }
}
