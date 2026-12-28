#pragma once
#include "../src/signal/OwnPluginClocks.h"
#include <cstdio>
#include <map>
#include <memory>
// Cakewalk Sonar (12-25) counts VST3 continuous time for every plug-in on its own. What must be
// seen as separate counts, what must never be, and the stopped measurement that follows.
// Included by StoppedMeasurementScope.h after StoppedStallCases.h.
namespace own_clocks_cases
{
using namespace hypha::signal_product;

// The registry's members and witness book, driven as a DAW calls its plug-ins.
struct Daw
{
    struct Member { EndpointIdentity identity {}; std::uint32_t witness {}; };
    struct Plug { Word serial {}; std::int64_t offset {}; bool called { true }; };
    static constexpr int frames = 480; // 10 ms at 48 kHz
    hypha::tests::ProductTestClock clock;
    const std::unique_ptr<WitnessBank> bank = std::make_unique<WitnessBank>();
    std::map<Word, Member> members;
    std::vector<Plug> plugs;
    OwnPluginClocks clocks;
    std::int64_t count { 100 * 48000 }; // the DAW's one count
    Word next {};
    ~Daw() { ownPluginClocksNote.store (0); }
    std::size_t add (std::int64_t offset = 0, std::uint32_t rate = 48000, std::uint8_t wrapper = 2)
    {
        Member m;
        m.identity.host.wrapper = wrapper;
        m.identity.host.clockSource = wrapper == 2 ? 1 : wrapper == 1 ? 2 : 3;
        m.identity.host.rate = rate;
        const auto serial = ++next;
        m.witness = bank->install (serial);
        require (m.witness != WitnessBank::missing, "a witness cell");
        members.emplace (serial, m);
        plugs.push_back ({ serial, offset });
        return plugs.size() - 1;
    }
    void remove (std::size_t i)
    {
        const auto serial = plugs[i].serial;
        bank->remove ({ members.at (serial).witness, serial });
        members.erase (serial);
        plugs[i].called = false;
    }
    void call (const Plug& plug)
    {
        const auto& m = members.at (plug.serial);
        NativeBlockFacts f {};
        f.tick = clock.nanos(); f.prepare = 1; f.positionValid = f.transport = f.recording = 1;
        f.position = 4800; f.frames = frames; f.channels = 2; f.precision = 32;
        f.rate = m.identity.host.rate; f.wrapper = m.identity.host.wrapper;
        f.source = m.identity.host.clockSource; f.render = count + plug.offset;
        bank->observe ({ m.witness, plug.serial }, f, WitnessObservation::quiet);
    }
    void turn()
    {
        for (const auto& plug : plugs) if (plug.called) call (plug);
        clock.advanceBlock (frames, 48000);
        count += frames;
    }
    // Ten blocks, then the look the 100 ms service gives: the answer after it.
    bool look (int times = 1)
    {
        for (int n = 0; n < times; ++n)
        {
            for (int i = 0; i < 9; ++i) turn();
            for (const auto& plug : plugs) if (plug.called) call (plug);
            clocks.look (members, *bank, clock.nanos());
            clock.advanceBlock (frames, 48000);
            count += frames;
        }
        return clocks.separate();
    }
};

inline void verifyCounts()
{
    const auto apart = [] (std::int64_t offset, const char* why)
    {
        Daw daw;
        daw.add(); daw.add (offset);
        require (! daw.look (20), why);
    };
    apart (0, "one shared count is never separate");
    apart (9600, "0.2 s ahead on one track");
    apart (43200, "0.9 s rendered ahead on one track");
    apart (-43200, "0.9 s behind");
    apart (48000, "exactly one second");
    apart (-48000, "exactly one second behind");
    for (const std::int64_t offset : { std::int64_t (48001), std::int64_t (-48001), std::int64_t (29 * 48000) })
    {
        Daw daw;
        daw.add(); daw.add (offset);
        require (! daw.look (2), "two looks are not enough");
        require (ownPluginClocksNote.load() == 0, "nothing to record yet");
        require (daw.look(), "the third look sees two separate counts");
        require (ownPluginClocksNote.exchange (0) == offset, "the distance waits for the record");
        require (daw.look (5) && ownPluginClocksNote.load() == 0, "recorded once, and the answer stays");
    }
    {
        Daw daw;
        daw.add(); const auto other = daw.add (29 * 48000);
        daw.plugs[other].called = false;
        require (! daw.look (20), "a plug-in the DAW never called");
        daw.plugs[other].called = true; daw.plugs[other].offset = 0;
        daw.look (2);
        daw.plugs[other].called = false; // suspended: its last block grows old
        for (int i = 0; i < 500; ++i) daw.turn();
        require (! daw.look (10), "one side stopped being called: its old block says nothing");
        daw.plugs[other].called = true;
        require (! daw.look (10), "and resuming on the shared count is not separate");
    }
    {
        // A DAW that renders ahead in bursts: the lead changes from block to block.
        Daw daw;
        daw.add(); const auto ahead = daw.add();
        for (int i = 0; i < 30; ++i)
        {
            daw.plugs[ahead].offset = (i % 7) * 7000;
            require (! daw.look(), "a changing lead below one second");
        }
    }
    for (const auto wrapper : { std::uint8_t (1), std::uint8_t (3) })
    {
        Daw daw;
        daw.add (0, 48000, wrapper); daw.add (29 * 48000, 48000, wrapper);
        require (! daw.look (20), "AU and AAX are not judged");
    }
    {
        Daw daw;
        daw.add(); daw.add (29 * 48000, 96000);
        require (! daw.look (20), "two sample rates are not compared");
    }
    {
        // A sample-rate change or a new device restarts the count one plug-in at a time.
        Daw daw;
        daw.add(); const auto other = daw.add();
        for (int round = 0; round < 4; ++round)
        {
            daw.plugs[other].offset = -90 * 48000;
            require (! daw.look (2), "a restart seen twice");
            daw.plugs[other].offset = 0;
            require (! daw.look(), "and agreeing again starts the count of looks over");
        }
        // The DAW moves its one count: the block before the move is compared once at most.
        daw.count += 100 * 48000;
        require (! daw.look (20), "a jump of the shared count");
    }
    {
        Daw daw;
        daw.add(); const auto old = daw.add();
        daw.look (3);
        daw.remove (old);
        daw.add();
        require (! daw.look (20), "a plug-in made again on the shared count");
    }
}

// The look walks every member under the registry mutex: what it costs with many of them.
inline void measureLook()
{
    for (const int plugIns : { 128, 256 })
    {
        Daw daw;
        for (int i = 0; i < plugIns; ++i) daw.add();
        double total = 0, longest = 0;
        constexpr int rounds = 200;
        for (int n = 0; n < rounds; ++n)
        {
            daw.clock.advance (std::chrono::milliseconds (100));
            for (const auto& plug : daw.plugs) daw.call (plug);
            const auto begin = std::chrono::steady_clock::now();
            daw.clocks.look (daw.members, *daw.bank, daw.clock.nanos());
            const auto us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - begin).count();
            total += us; longest = std::max (longest, us);
            daw.count += 4800;
        }
        require (! daw.clocks.separate(), "a full session on one count");
        std::printf ("OWN_CLOCKS_LOOK\tplugins=%d\tmean_us=%.1f\tmax_us=%.1f\n", plugIns, total / rounds, longest);
    }
}

// The processor's one new line: a stopped VST3 count is withheld once the answer is in.
inline void verifyProcessorClock (EndpointIdentity id)
{
    struct Head final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p; p.setIsPlaying (playing); p.setTimeInSamples (330000);
            p.setKirinAuxiliaryClockSource (source); p.setKirinAuxiliaryClockSamples (continuous);
            p.setKirinVst3StopContextPresent (true); p.setKirinVst3TransportContextPresent (true);
            return p;
        }
        bool playing = false; std::int64_t continuous = 1000000; int source = 1;
    } head;
    resetOwnPluginClocksForTest();
    hypha::tests::ProductTestClock clock;
    const auto make = [&] (juce::AudioProcessor::WrapperType wrapper)
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
        auto made = std::make_unique<Processor> (Processor::Role::Post);
        made->setPlayHead (&head);
        hypha::tests::prepareFixtureProcessor (*made, 48000, 512);
        LiveTimingFixtureAccess::enableFixtureWrites (*made);
        return made;
    };
    const auto vst3 = make (juce::AudioProcessor::wrapperType_VST3);
    const auto au = make (juce::AudioProcessor::wrapperType_AudioUnit);
    juce::AudioBuffer<float> audio (1, 512);
    juce::MidiBuffer midi;
    const auto run = [&] (Processor& p, int blocks)
    {
        for (int i = 0; i < blocks; ++i)
        {
            if (i % 4 == 0) LiveTimingFixtureAccess::service (p);
            audio.clear();
            p.processBlock (audio, midi);
            clock.advanceBlock (512, 48000);
            head.continuous += 512;
        }
    };
    const auto continuousTime = [&] (Processor& p) { return LiveTimingFixtureAccess::hostProcessClock (p).auxiliary; };
    run (*vst3, 80);
    require (continuousTime (*vst3).valid, "one shared count keeps the DAW's continuous time");

    // Two more Hyphas of this process whose counts stand 29 s apart.
    const auto* api = kirin_hypha_product_signal_v1();
    Word tokens[2] {};
    for (int i = 0; i < 2; ++i)
    {
        put (id.instance, i ? "ownclockb" : "ownclocka");
        tokens[i] = api->registerEndpoint (&id);
        require (tokens[i] != 0, "register an observer");
    }
    NativeBlockFacts f {};
    f.prepare = 1; f.positionValid = f.transport = f.recording = 1; f.source = 1; f.wrapper = 2;
    f.frames = 480; f.rate = 48000; f.channels = 2; f.precision = 32;
    for (int n = 0; n < 40; ++n)
    {
        f.tick = clock.nanos();
        for (int i = 0; i < 2; ++i)
        {
            f.render = 96000 + n * 480 + i * 29 * 48000;
            api->observeInput (tokens[i], api->witnessIndex (tokens[i]), &f,
                               static_cast<std::uint8_t> (WitnessObservation::quiet));
        }
        api->collectRetired();
        clock.advanceBlock (480, 48000);
    }
    require (kirin_hypha_product_own_clocks_v1() == 1, "the registry saw two separate counts");
    for (const auto token : tokens) api->detach (token);

    run (*vst3, 80);
    const auto stopped = continuousTime (*vst3);
    require (! stopped.valid && stopped.source == hypha::AuxiliaryClockSource::vst3Continuous,
             "stopped, a count of one plug-in is handed over as no continuous time");
    head.playing = true;
    require (continuousTime (*vst3).valid, "playing keeps the DAW's continuous time");
    head.playing = false;
    require (! continuousTime (*vst3).valid, "and the next stop withholds it again");
    head.source = 2;
    run (*au, 80);
    require (continuousTime (*au).valid, "an Audio Unit keeps its render clock");
    vst3->releaseResources(); au->releaseResources();
    resetOwnPluginClocksForTest();
}

// Real endpoints, registry and owner: a stopped AUTO from the offer to its results.
// `studioAu`: Studio Pro counts sample time per Audio Unit, so its pair is known by the DAW's name.
inline void verifyThrough (EndpointIdentity id, std::int64_t preAhead, const char* project, bool sonar = false,
                           bool studioAu = false)
{
    resetOwnPluginClocksForTest();
    hypha::tests::ProductTestClock clock;
    // A VST3 host family with a judged row on this Mac: the owner refuses any other (FAMILY).
    const hypha::host_identity::MeasureIdentity reaper { "macOS 24G720", "x86_64", "REAPER", "7.71" };
    const hypha::host_identity::MeasureIdentity studio { "macOS 24G720", "x86_64", "Studio Pro", "8.2.0" };
    const juce::ScopedValueSetter<const hypha::host_identity::MeasureIdentity*> standIn (
        hypha::signal_measure::testTrialHost, studioAu ? &studio : &reaper);
    StalledEndpoints pair (studioAu ? describedStopped (id, "Studio Pro", "8.2.0", 1)
                                    : describedStopped (id, "REAPER", "7.71", 2), project, false, &clock);
    // Studio Pro does not tell its device buffer: the user has confirmed it, as every take there needs.
    confirmed_buffer::Request choice {};
    const auto book = [&] (unsigned op) {
        Word identity {};
        (void) kirin_hypha_product_confirmed_buffer_v1 (op, &choice, &identity, sizeof (choice));
        return identity;
    };
    if (studioAu)
    {
        put (choice.project, project); put (choice.instance, "stallpost"); put (choice.executable, "Studio Pro");
        choice.prepare = id.host.prepare; choice.now = clock.nanos(); choice.pid = id.process;
        choice.rate = 48000; choice.frames = 128; choice.post = choice.wrapper = 1;
        (void) book (confirmed_buffer::opConfirm);
        pair.preId.host.deviceIdentity = pair.postId.host.deviceIdentity = book (confirmed_buffer::opPeek);
        require (pair.postId.host.deviceIdentity != 0, "a confirmed buffer");
    }
    pair.preAhead = preAhead;
    pair.through = true;
    // As the processor does: the endpoint is described by what its own blocks showed.
    const auto describe = [&] (ProductEndpoint& e, EndpointIdentity& endpoint)
    {
        HostEvidence seen {};
        const bool known = e.passiveBlocks.read (seen, clock.nanos());
        endpoint.host.clockSource = known ? seen.clockSource : 0;
        if (known) endpoint.host.clockEpoch = seen.clockEpoch;
    };
    const auto round = [&] (int i)
    {
        if (i % 5 == 0) { describe (pair.pre, pair.preId); describe (pair.post, pair.postId); pair.tick(); }
        pair.block();
        clock.advanceBlock (1024, 48000);
    };
    if (sonar)
    {
        // Sonar has no judged row on this Mac, so it only names itself; REAPER then stands for the owner.
        auto named = pair.preId, post = pair.postId;
        put (named.host.executable, "Sonar"); put (post.host.executable, "Sonar");
        pair.pre.service (named, nullptr); pair.post.service (post, nullptr);
        require (pair.pre.ownPluginClock() && pair.post.ownPluginClock(), "Sonar is known by its name at once");
    }
    for (int i = 0; i < 300; ++i) round (i);
    pair.untilPressable (round);
    const bool separate = preAhead != 0 || sonar || studioAu;
    require ((kirin_hypha_product_own_clocks_v1() == 1) == (separate && ! sonar && ! studioAu)
             && pair.pre.ownPluginClock() == separate && pair.post.ownPluginClock() == separate,
             "both plug-ins hear the registry's one answer, or know the DAW by its name");
    require (pair.preId.host.clockSource == (separate ? KIRIN_HYPHA_CLOCK_STOPPED_PAIR : 1)
             && pair.postId.host.clockSource == pair.preId.host.clockSource,
             "only separate counts take the pair's own count");
    require (pair.wasReady && pair.pressOnceReady (1), "stopped AUTO starts");
    Word previous = 0, sequence = 1;
    int results = 0;
    for (int i = 0; i < 8000 && results < 2; ++i)
    {
        stoppedRealTime();
        round (i);
        if (results == 0 && i % 5 == 0 && pair.pressOnceReady (sequence + 1)) ++sequence;
        NativeResult receipt {};
        if (pair.post.takeResult (receipt) && receipt.run && receipt.run != previous)
        { previous = receipt.run; ++results; }
    }
    std::printf ("OWN_CLOCKS_THROUGH\tpre_ahead=%lld\tresults=%d\n", static_cast<long long> (preAhead), results);
    require (sequence == 2, "two presses on shared or separate clocks");
    require (results >= 2, "the stopped measurement goes on from take to take");
    (void) pair.post.releaseOutput();
    if (studioAu) (void) book (confirmed_buffer::opWithdraw);
}
}

inline void verifyOwnPluginClocks (hypha::signal_product::EndpointIdentity id)
{
    using namespace own_clocks_cases;
    // Every stopped case before this one ran on shared counts, or must have said so.
    require (kirin_hypha_product_own_clocks_v1() == 0, "no earlier case was taken for separate counts");
    verifyCounts();
    measureLook();
    resetOwnPluginClocksForTest();
}

// Run last by kirin_processor_wall_clock (360 s limit), not by the format transition entry: these
// take about 19 s and that entry already uses about 45 s of its 90 s.
inline void verifyOwnPluginClocksThrough()
{
    using namespace own_clocks_cases;
    hypha::signal_product::EndpointIdentity id {};
   #if JUCE_WINDOWS
    id.process = static_cast<std::uint32_t> (_getpid());
   #else
    id.process = static_cast<std::uint32_t> (getpid());
   #endif
    id.post = 1;
    id.host.prepare = id.host.clockEpoch = 1;
    id.host.frames = 480; id.host.wrapper = 2; id.host.channels = 2; id.host.precision = 32;
    id.host.rate = 48000; id.host.clockSource = 1;
    std::strcpy (id.project, "cccccccc-0000-0000-0000-000000000003");
    std::strcpy (id.instance, "passive");
    std::strcpy (id.build, HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE ":" JucePlugin_VersionString);
    resetOwnPluginClocksForTest();
    verifyThrough (id, 29 * 48000, "c11c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
    verifyThrough (id, 0, "c21c2a4e-bbbb-4c8e-9d2b-0a1b2c3d4e5f");
    // 12-26: Sonar's two counts stood closer than a second, which no look at the numbers may judge.
    verifyThrough (id, 3 * 1024, "c31c2a4e-cccc-4c8e-9d2b-0a1b2c3d4e5f", true);
    verifyThrough (id, 0, "c41c2a4e-dddd-4c8e-9d2b-0a1b2c3d4e5f", true);
   #if JUCE_MAC
    // 12-27: Studio Pro's Audio Units, PRE put in long after POST, and both opened with the project.
    verifyThrough (id, -90 * 48000, "c51c2a4e-eeee-4c8e-9d2b-0a1b2c3d4e5f", false, true);
    verifyThrough (id, 0, "c61c2a4e-ffff-4c8e-9d2b-0a1b2c3d4e5f", false, true);
   #endif
    verifyProcessorClock (id);
    resetOwnPluginClocksForTest();
}
