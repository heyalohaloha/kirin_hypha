#pragma once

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
    rejects ([] (auto& f) { f.source = 0; }, State::renderClock);
    rejects ([] (auto& f) { f.render = -1; }, State::renderClock);
    rejects ([] (auto& f) { f.bypass = 1; }, State::recordingOrBypass);
    rejects ([] (auto& f) { f.offline = 1; }, State::recordingOrBypass);
    rejects ([] (auto& f) { f.busy = 1; }, State::output);
    rejects ([] (auto& f) { f.channels = 6; }, State::format);
    ++second.position;
    second.tick += 10000000; second.render += second.frames;
    ready.observeNativeBlock (second);
    check (ready, second.tick, false, State::gathering);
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

// The stopped pair window proves order and a relative sample count only.
// It cannot be used as a VST3 continuous stamp, even after half a second.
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
    StoppedPairWindow window (run);
    for (Word n = 0; n < 54; ++n)
    {
        const auto worker = 17 + (n % 2);
        const auto a = window.push (false, block (n, false), worker);
        const auto z = window.push (true, block (n, true), worker);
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
                require (shortRun.push (post, block (n, post, period), 1).state == State::gathering,
                         "both elapsed time and sample count required");
    }
    auto moved = block (54, false);
    ++moved.position;
    require (window.push (false, moved, 1).state == State::unknown && window.failed()
             && window.push (false, block (54, false), 1).state == State::unknown,
             "seek rejects the whole generation, even on return");
    const auto rejects = [&] (auto edit) {
        StoppedPairWindow bad (run);
        auto f = block (0, true);
        edit (f);
        require (bad.push (false, block (0, false), 7).state == State::gathering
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
    require (twice.push (false, block (0, false), 1).state == State::gathering
             && twice.push (false, block (1, false), 1).state == State::unknown,
             "second PRE cannot cover an omitted POST");
    require (other.push (false, block (0, false), 1).state == State::gathering
             && other.push (true, block (0, true), 2).state == State::unknown,
             "reject a worker change inside the pair");
    require (late.push (false, block (0, false), 1).state == State::gathering
             && late.push (true, block (0, true), 1).state == State::gathering
             && late.push (false, block (10, false), 1).state == State::unknown,
             "a 100 ms gap for either role is terminal");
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
            require (authority.accept (post, f) && authority.gathering (post) == (n < 51),
                     "the pair independently establishes both halves");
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
        require (successor.accept (post, block (54, post)) && successor.observe (post, host, facts)
                 && facts.position == 54 * 480 && facts.source == KIRIN_HYPHA_CLOCK_STOPPED_PAIR,
                 "an adjacent stage cannot rewind the pair coordinate");
    auto changed = block (55, false);
    ++changed.position;
    require (! passivePre.observeNativeBlock (changed) && ! passivePre.read (evidence, changed.tick)
             && ! successor.accept (false, changed) && ! successor.observe (false, host, facts)
             && ! authority.accept (false, block (56, false)),
             "position change revokes the shared window across successors");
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
        require (nativeClock.accept (post, native) && nativeClock.observe (post, host, facts)
                 && facts.source == KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE
                 && facts.position == host.auxiliary.samples && facts.clockId == run.pair.clock
                 && facts.epoch == run.preparation, "continuous stamps keep their native provenance");
    }
    require (! nativeClock.accept (false, block (1, false)) && ! nativeClock.observe (false, host, facts),
             "disappearance of continuous samples revokes PRE even on a stable playhead");
}
