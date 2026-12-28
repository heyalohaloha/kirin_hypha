#pragma once
#include <chrono>
#include <memory>
// The DAW window stops (auto-save, a slow disk, a loaded machine) while its audio goes on.
// REAPER 2026-12-23 07:32: an offer that only waited for its press was withdrawn after
// 2003 ms, and the user went back from the -14 dBFS check to the first one.
// Included by StoppedMeasurementScope.h after StoppedWitnessLateCases.h.

// Both real endpoints, driven as the plug-ins drive them: blocks and window ticks apart.
struct StalledEndpoints
{
    using Word = hypha::signal_product::Word;
    // Its own host, or a guest in another one's: then only that host moves the clock.
    const std::unique_ptr<hypha::tests::ProductTestClock> own;
    hypha::tests::ProductTestClock& clock;
    hypha::signal_product::ProductEndpoint pre, post;
    hypha::signal_product::EndpointIdentity preId, postId;
    hypha::signal_product::RunSpec spec {};
    hypha::signal_product::Status state {};
    // What the host tells with every block from now on.
    struct Told { std::uint8_t transport { 1 }; bool bypass {}, recording {}; int frames { 1024 }; } told;
    std::int64_t render { 96000 };
    // A DAW that counts continuous time for every plug-in: how far PRE's count stands from POST's.
    std::int64_t preAhead {};
    float preOut {};
    bool wasReady {}, wasRevoked {}, through {};
    int readyBlocks {}; // in a row, up to the latest block
    // A chain that drops channels (bit 0 left, bit 1 right), a constant input to
    // POST in place of the chain, and the loudest sample POST let out.
    unsigned silentChannels {};
    float postIn {}, postOut {}, postFirst {}; // and the first sample of that block

    StalledEndpoints (const hypha::signal_product::EndpointIdentity& base, const char* project, bool signal = false,
                      hypha::tests::ProductTestClock* host = nullptr)
        : own (host ? nullptr : std::make_unique<hypha::tests::ProductTestClock>()), clock (host ? *host : *own),
          preId (base), postId (base)
    {
        using namespace hypha::signal_product;
        put (preId.project, project); put (preId.instance, "stallpre"); preId.post = 0;
        put (postId.project, project); put (postId.instance, "stallpost"); postId.post = 1;
        spec.plan = spec.revision = spec.automatic = 1; spec.pair = 1;
        put (spec.project, project); put (spec.preId, "stallpre");
        if (signal)
        {
            spec.automatic = 0; spec.peakCentidB = -1800;
            spec.program.id = 1; spec.program.seed = 1; spec.program.hz = 1000.;
            spec.program.peak = -18.; spec.program.frames = 48000;
            spec.program.repeats = 3; spec.program.wave = 1; spec.program.purpose = 1;
        }
        if (host) return; // its host drives it
        for (int i = 0; i < 4; ++i) block();
        tick(); tick();
        require (post.currentActionGeneration() != 0, "both endpoints publish the offer");
    }
    // What a window tick reads. The plug-in stamps the read before it serves the pair.
    void read (bool preToo = true)
    {
        if (preToo) pre.observedHostAt (clock.nanos());
        post.observedHostAt (clock.nanos());
    }
    void tick()
    {
        read();
        pre.service (preId, nullptr);
        post.service (postId, &spec);
        pre.service (preId, nullptr);
    }
    // The whole take runs in the precision and the channels of the host it was offered for.
    void block (bool inspect = true)
    { if (postId.host.precision == 64) blockOf<double> (inspect); else blockOf<float> (inspect); }
    template <typename Sample>
    void blockOf (bool inspect)
    {
        using namespace hypha;
        juce::AudioBuffer<Sample> pcm (postId.host.channels, told.frames);
        const auto& h = postId.host;
        HostProcessClock at {};
        at.hasPosition = true; at.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE; at.positionSamples = 4800;
        at.auxiliary = { render, static_cast<AuxiliaryClockSource> (h.clockSource), true };
        const auto count = h.wrapper == 2 ? AuxiliaryClockSource::vst3Continuous : at.auxiliary.source;
        at.playing = told.transport == 2;
        const auto now = clock.nanos();
        const auto side = [&] (signal_product::ProductEndpoint& e, bool isPost) {
            hypha::signal_product::LastPre tail {};
            auto seen = at; // as readHostProcessClock hands a stopped VST3 count over
            seen.auxiliary = e.ownPluginClock() && ! at.playing ? HostAuxiliaryClock { 0, count, false }
                : HostAuxiliaryClock { render + (isPost ? 0 : preAhead), count, true };
            e.process (pcm, seen, isPost ? clock.nanos() : now, h.prepare, h.rate, h.wrapper, isPost, pcm.getNumChannels(), told.transport,
                       false, told.bypass, false, told.recording, isPost ? nullptr : &tail);
            if (! isPost) e.finishPre (tail);
        };
        pcm.clear();
        side (pre, false);
        preOut = static_cast<float> (pcm.getMagnitude (0, pcm.getNumSamples()));
        if (! through) pcm.clear();
        for (int ch = 0; ch < pcm.getNumChannels(); ++ch)
        {
            if (silentChannels & (1u << ch)) pcm.clear (ch, 0, pcm.getNumSamples());
            if (postIn != 0.0f)
                juce::FloatVectorOperations::fill (pcm.getWritePointer (ch), static_cast<Sample> (postIn), pcm.getNumSamples());
        }
        // The pair's own count needs POST's block to come after PRE's on the callback clock.
        if (pre.ownPluginClock()) clock.advance (std::chrono::microseconds (1));
        side (post, true);
        postOut = static_cast<float> (pcm.getMagnitude (0, pcm.getNumSamples()));
        postFirst = static_cast<float> (std::abs (pcm.getSample (0, 0)));
        if (inspect)
        {
            const bool answered = post.inspectCurrent (state);
            wasReady = answered && state.ready;
            wasRevoked = ! answered || state.revoked;
            readyBlocks = wasReady ? readyBlocks + 1 : 0;
        }
        if (own) clock.advanceBlock (told.frames, h.rate);
        render += told.frames;
    }
    // Blocks with a window tick every five of them, as a plug-in timer gives.
    void play (int blocks)
    { for (int i = 0; i < blocks; ++i) { if (i % 5 == 0) tick(); block(); } }
    // PRE's answer reaches the offer through the pair's own reader thread. On a loaded machine the test
    // clock can be through a fixed number of blocks before that thread ran once (hosted macOS, 2026-12-28).
    // So the blocks go on, now with real time, until the offer has stood ready for the second a press needs.
    bool pressable() const { return Word (readyBlocks) * Word (told.frames) * 4 > Word (postId.host.rate) * 5; }
    template <typename Round> void untilPressable (Round&& round)
    { for (int i = 0; i < 4000 && ! pressable(); ++i) { stoppedRealTime(); round (i); }
      require (pressable(), "the offer stands ready for the second a press needs"); }
    void playUntilPressable()
    { play (110); untilPressable ([this] (int i) { if (i % 5 == 0) tick(); block(); }); }
    // The window does not answer; audio does.
    void stall (int milliseconds)
    { for (const auto end = clock.nanos() + Word (milliseconds) * 1000000ULL; clock.nanos() < end;) block(); }
    bool press (Word sequence)
    { return post.userAction (hypha::signal_measure::NativeCallback::UserAction::start, sequence); }
    // These hosts supply no single-output proof. Never press through an unexpected offer.
    static bool pressOffer (hypha::signal_product::ProductEndpoint& endpoint,
                            hypha::signal_product::Status& offer, Word sequence)
    {
        if (sequence > 2 || ! endpoint.inspectCurrent (offer) || ! offer.ready) return false;
        require ((sequence == 1 && offer.stage == 1) || (sequence == 2 && offer.stage == 3),
                 "only the first pilot and the question after two quiet pilots need a press");
        return endpoint.userAction (hypha::signal_measure::NativeCallback::UserAction::start, sequence);
    }
    bool pressOnceReady (Word sequence) { return pressOffer (post, state, sequence); }
};

// A normal AUTO run must cross real take boundaries with POST still protected.
inline void verifyN1860AutoOwnerHandoff (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    StalledEndpoints pair (describedStopped(id, "Logic Pro", "AUHostVersion 0x000c0400", 1),
                           "2f1c2a4e-bbbb-4c8e-9d2b-0a1b2c3d4e7b");
    pair.through = true;
    pair.playUntilPressable();
    require(pair.wasReady && pair.pressOnceReady (1), "N1860 real AUTO start");
    Word previousRun = 0;
    unsigned distinct = 0;
    // Three takes cross the ten-second registry deadline with no more presses after the question.
    Word sequence = 1;
    for (int i=0; i<8000 && distinct<3; ++i)
    {
        stoppedRealTime();
        if (i % 5 == 0) pair.tick(); pair.block();
        if (distinct == 0 && i % 5 == 0 && pair.pressOnceReady(sequence+1)) ++sequence;
        NativeResult receipt {};
        if (pair.post.takeResult(receipt) && receipt.run && receipt.run != previousRun)
        {
            previousRun = receipt.run;
            ++distinct;
            require(receipt.receipt != 0, "N1860 qualified real receipt");
            require(pair.post.ownsPostOutput(), "N1860 continuous mute ownership during next take");
        }
        // A transient absent status during transfer is valid; the deadline is the oracle.
        (void) pair.wasRevoked;
    }
    require (sequence == 2, "two presses must cover all three takes");
    require(distinct >= 3, "N1860 automatic next take could not reacquire and renew");
    (void) pair.post.releaseOutput(); // explicit fixture cleanup after witnessed result
}

inline void verifyStalledWindow (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    const auto described = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    {
        StalledEndpoints pair (described, "1f1c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
        pair.playUntilPressable();
        require (pair.wasReady, "offer ready");
        const auto offer = pair.post.currentActionGeneration();
        for (const int gone : { 2500, 9000 })
        {
            pair.stall (gone);
            require (! pair.wasRevoked && pair.post.currentActionGeneration() == offer,
                     "a waiting offer outlives a stalled window");
            require (! pair.press (1), "nothing starts on evidence from before the stall");
            pair.playUntilPressable();
            require (pair.wasReady && pair.post.currentActionGeneration() == offer,
                     "the same offer can be pressed again after the window came back");
        }
        pair.tick();
        require (pair.press (2), "press after the stall");
        for (int i = 0; i < 600 && pair.preOut == 0.0f && ! pair.wasRevoked; ++i)
        {
            stoppedRealTime();
            pair.play (1);
        }
        require (pair.preOut > 0.0f && ! pair.wasRevoked, "and the test signal starts");
    }
    {
        StalledEndpoints pair (described, "2f1c2a4e-bbbb-4c8e-9d2b-0a1b2c3d4e5f");
        pair.playUntilPressable();
        require (pair.wasReady, "offer ready");
        pair.stall (10100);
        require (pair.wasRevoked, "ten seconds without the window still end the offer");
    }
    {
        // Only the POST read its host again: the press is accepted, the PRE must not begin.
        StalledEndpoints pair (described, "3f1c2a4e-cccc-4c8e-9d2b-0a1b2c3d4e5f");
        pair.playUntilPressable();
        pair.stall (2500);
        pair.read (false);
        for (int i = 0; i < 60; ++i) { if (i % 5 == 0) pair.read (false); pair.block(); }
        require (pair.wasReady && pair.press (1), "the POST accepts a press on its own fresh evidence");
        for (int i = 0; i < 600 && ! pair.wasRevoked; ++i)
        {
            stoppedRealTime();
            if (i % 5 == 0) pair.read (false);
            pair.block();
            require (pair.preOut == 0.0f, "no test signal leaves a PRE whose evidence is too old to start");
        }
        require (pair.wasRevoked, "that take ends instead");
    }
}

#include "StoppedBoundaryCases.h"
