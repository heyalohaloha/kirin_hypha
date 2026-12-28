#pragma once
// v392s audit: a witness that could not be read at the start, a POST added
// during a run, and a replaced device-buffer confirmation.
// Included by StoppedMeasurementScope.h.
#include <cstdlib>
#include "../src/signal/ProductEndpoint.h"

// The registry only publishes a pair whose described DAW is the running one. An offer that names the
// version Logic reported ("AUHostVersion 0x…") is only ever made in macOS's Audio Unit helper, so that
// is the process here. Letting the process call itself Logic hid the refusal of 12-26.
struct StoppedTestHost
{
    const hypha::host_identity::MeasureIdentity helper { "macOS 24G720", "x86_64", "AUHostingServiceXPC_arrow", "1.0" };
    StoppedTestHost() { hypha::signal_measure::testTrialHost = &helper; }
    ~StoppedTestHost() { hypha::signal_measure::testTrialHost = nullptr; }
};

inline hypha::signal_product::NativeBlockFacts stoppedWitnessBlock()
{
    hypha::signal_product::NativeBlockFacts f {};
    f.prepare = 1; f.positionValid = f.transport = f.recording = 1;
    f.source = 2; f.frames = 480; f.rate = 48000; f.channels = 2; f.precision = 32; f.wrapper = 1;
    return f;
}

inline void verifyUnreadWitnesses (const hypha::signal_product::EndpointIdentity& a,
    const hypha::signal_product::EndpointIdentity& z, const hypha::signal_product::EndpointIdentity& w)
{
    using namespace hypha::signal_product;
    using O = WitnessObservation;
    hypha::tests::ProductTestClock wall;
    auto bank = std::make_unique<WitnessBank>();
    auto f = stoppedWitnessBlock();
    const auto play = [&] (WitnessBank::Key key, O input) {
        f.tick = wall.nanos();
        bank->observe (key, f, input);
        wall.advanceBlock (480, 48000); f.render += 480;
    };
    // A POST of another track that had not reported one block when the run was
    // pinned. It has no interval number; that is not "it has its own sound".
    const WitnessBank::Key late { bank->install (31), 31 };
    WitnessBank::Group g;
    addStoppedObserver (g, a, z, 2, w, late);
    wall.advanceBlock (480, 48000);
    require (bank->pin (g), "an unread witness does not block the start");
    play (late, O::heard);
    require (bank->current (g, wall.nanos()) == O::heard, "sound heard by an unread witness is a leak");

    // Another PRE saved with this pair is watched again; the pair's own PRE is not.
    auto other = a;
    WitnessBank::Group saved;
    addStoppedObserver (saved, a, z, 2, other, { bank->install (32), 32 }, 40);
    addStoppedObserver (saved, a, z, 2, other, { bank->install (40), 40 }, 40);
    require (saved.observed.size() == 1 && saved.observed[0].second == 32 && ! saved.master,
             "the other PRE saved with this pair stays observed");

    // Added during a run: only sound heard while the test signal can be out is a leak.
    const auto newcomer = [&] (Word serial) { return WitnessBank::Key { bank->install (serial), serial }; };
    const auto judged = [&] (WitnessBank::Group& run, Word first, Word last) {
        bank->settle (run, first, last);
        return bank->current (run, wall.nanos());
    };
    const auto quietFor = [&] (WitnessBank::Key key, int blocks) { for (int i = 0; i < blocks; ++i) play (key, O::quiet); };
    // Sound only while the PRE is quiet: before the first signal, and 2 s after the last.
    const auto own = newcomer (33);
    WitnessBank::Group run;
    bank->addLate (run, own, wall.nanos());
    play (own, O::heard);
    require (judged (run, 0, 0) == O::unobserved, "no signal yet: its own sound");
    quietFor (own, 3);
    const auto first = wall.nanos();
    require (judged (run, first, first) == O::unobserved, "sound from before the signal is not ours");
    wall.advance (std::chrono::nanoseconds (2500000000LL));
    play (own, O::heard);
    require (judged (run, first, first) == O::unobserved, "sound long after the PRE ended is its own");
    // Quiet newcomer that then receives the signal.
    const auto quiet = newcomer (35);
    WitnessBank::Group clean;
    bank->addLate (clean, quiet, wall.nanos());
    play (quiet, O::quiet);
    const auto sent = wall.nanos();
    require (judged (clean, sent, sent) == O::unobserved, "quiet newcomer");
    play (quiet, O::heard);
    require (judged (clean, sent, sent) == O::heard, "a quiet newcomer reports a later leak");
    // Receiving from its first block and still sounding 2 s after the PRE ended.
    const auto echo = newcomer (34);
    WitnessBank::Group tail;
    const auto began = wall.nanos();
    bank->addLate (tail, echo, began);
    play (echo, O::heard);
    require (judged (tail, began, wall.nanos()) == O::heard, "sound during the test signal is a leak at once");
    for (int i = 0; i < 250; ++i) play (echo, O::heard);
    require (judged (tail, began, began) == O::heard, "and it stays a leak");
    auto stranger = w, master = w;
    require (! requiresRequalification (a, z, stranger), "an unrelated POST keeps the run");
    std::strcpy (stranger.project, z.project);
    require (requiresRequalification (a, z, stranger), "a POST saved with the pair asks again");
    auto routed = a, routedPost = z;
    routed.route = routedPost.route = 1; routed.topology = routedPost.topology = master.topology = 9;
    master.route = 2;
    require (requiresRequalification (routed, routedPost, master), "the downstream master asks again");
}

// The receipt reader is a real thread: give it real time between virtual blocks.
// KIRIN_STOPPED_PACE_MS gives a loaded machine more real time for each simulated block.
inline void stoppedRealTime()
{
    static const int pace = [] { const auto* told = std::getenv ("KIRIN_STOPPED_PACE_MS"); return told ? std::atoi (told) : 2; }();
    std::this_thread::sleep_for (std::chrono::milliseconds (pace));
}

// One published AUTO pair, driven block by block through the registry.
struct StoppedRig
{
    using Word = hypha::signal_product::Word;
    hypha::tests::ProductTestClock clock;
    const hypha::signal_product::SignalBridgeV1* api = kirin_hypha_product_signal_v1();
    hypha::signal_product::EndpointLease ports[2] {}, extra[2] {};
    hypha::signal_product::NativeBlockFacts f {};
    hypha::signal_product::Status state {};
    std::array<float, 1024> left {}, right {};
    bool wrote {}; // the PRE's latest block carried the test signal
    int readyBlocks {}; // in a row, up to the latest block
    bool unplaced {}; // the DAW gives the watchers no position in this block
    bool through {}; // POST receives what PRE put out, as an empty chain does
    float preInput {}, postPeak {}; // what the DAW feeds PRE; what the last POST block let out
    bool mayReturn {}, returned {};
    float hiss {}; // peak of the steady noise a plug-in between PRE and POST adds
    std::uint32_t hissSeed { 1 };
    hypha::signal_product::EndpointIdentity id;
    // What keeps the speakers muted, asked and told by every POST block as the endpoint does:
    // PRE sends nothing before this has taken note of the mute.
    KirinPostHold* const hold { kirin_hypha_post_hold_create (clock.nanos()) };
    // watched: a third POST of the same project exists at the offer, so the pair must keep hearing it (extra[0]).
    StoppedRig (const hypha::signal_product::EndpointIdentity& base, const char* project, bool watched = false) : id (base)
    {
        using namespace hypha::signal_product;
        const auto& h = id.host;
        for (int i = 0; i < 2; ++i)
        {
            put (id.project, project); put (id.instance, i ? "latepost" : "latepre");
            id.post = static_cast<std::uint8_t> (i);
            ports[i].serial = api->registerEndpoint (&id);
            require (ports[i].serial != 0, "register the pair");
        }
        if (watched)
        {
            put (id.instance, "watcher"); id.post = 1;
            extra[0].serial = api->registerEndpoint (&id);
            require (extra[0].serial != 0, "register the watcher");
        }
        RunSpec spec {};
        spec.plan = spec.revision = spec.automatic = 1; spec.pair = ports[0].serial;
        put (spec.project, project); put (spec.preId, "latepre");
        require (api->preparePair (ports[1].serial, &spec) != 0, "prepare the AUTO offer");
        for (auto& port : ports)
            require (api->acquireTrial (port.serial, &port) && api->publish (&port), "publish trial");
        f.prepare = h.prepare; f.positionValid = f.transport = f.recording = 1;
        f.position = 4800; f.render = 96000; f.source = h.clockSource; f.wrapper = h.wrapper;
        f.channels = h.channels; f.rate = h.rate; f.frames = h.frames; f.precision = h.precision;
    }
    void block (hypha::signal_product::WitnessObservation first, hypha::signal_product::WitnessObservation second)
    {
        using namespace hypha::signal_product;
        f.tick = clock.nanos();
        const WitnessObservation inputs[] { first, second };
        auto seen = f;
        if (unplaced) seen.positionValid = 0;
        for (int i = 0; i < 2; ++i)
            if (extra[i].serial)
                api->observeInput (extra[i].serial, api->witnessIndex (extra[i].serial), &seen,
                                   static_cast<std::uint8_t> (inputs[i]));
        left.fill (preInput); right.fill (preInput);
        api->process32 (&ports[0], &f, left.data(), right.data());
        wrote = false;
        for (const float v : left) wrote = wrote || (v != 0.0f && v != preInput);
        if (! through) { left.fill (0); right.fill (0); }
        if (hiss > 0.0f)
            for (std::size_t i = 0; i < left.size(); ++i)
            {
                hissSeed = hissSeed * 1664525u + 1013904223u;
                const auto added = hiss * float (std::int32_t (hissSeed)) / 2147483648.0f;
                left[i] += added; right[i] += added;
            }
        float heard = 0;
        for (const float v : left) heard = std::max (heard, std::abs (v));
        const auto& lease = ports[1];
        f.released = kirin_hypha_post_hold_starts_block (hold, f.tick, f.transport == 2, f.frames, lease.action, lease.run);
        const auto result = api->process32 (&ports[1], &f, left.data(), right.data());
        f.released = {};
        if (kirin_hypha_post_hold_block (hold, f.tick, f.transport == 2, f.rate, f.frames, heard, 0,
                                         (result & muted) != 0, result & releaseWordBits, lease.action, lease.run) == 1)
        { left.fill (0); right.fill (0); }
        postPeak = 0;
        for (const float v : left) postPeak = std::max (postPeak, std::abs (v));
        for (const auto& port : ports) api->observeHost (port.serial, f.tick);
        api->collectRetired();
        // A take whose POST came back is handed to its successor and no longer answers.
        returned = ! api->control (&ports[1], inspect, 0, 0, &state);
        require (! returned || mayReturn, "inspect the offer");
        readyBlocks = ! returned && state.ready ? readyBlocks + 1 : 0;
        clock.advanceBlock (1024, 48000); f.render += 1024;
    }
    void quiet (int blocks)
    { for (int i = 0; i < blocks; ++i) block (hypha::signal_product::WitnessObservation::quiet,
                                               hypha::signal_product::WitnessObservation::quiet); }
    // The pair's reader thread makes the offer ready: on a loaded machine the blocks go on, with real
    // time, until it has stood ready for the second a press needs.
    void untilReady()
    {
        for (int i = 0; i < 4000 && readyBlocks * 1024 * 4 <= 48000 * 5; ++i) realBlock();
        require (readyBlocks * 1024 * 4 > 48000 * 5, "the offer stands ready for the second a press needs");
    }
    void pressAndSound()
    {
        using namespace hypha::signal_product;
        quiet (110); untilReady();
        require (state.ready, "offer ready");
        require (api->control (&ports[1], press, state.generation, 1, &state), "press");
        awaitSignal();
    }
    void realBlock()
    {
        stoppedRealTime();
        quiet (1);
    }
    void awaitSignal()
    {
        for (int i = 0; i < 600 && ! wrote && ! state.revoked; ++i)
        {
            realBlock();
        }
        if (! wrote || state.revoked)
            std::printf ("stopped rig: wrote %d revoked %d stage %u level %u trip %d\n", int (wrote),
                         int (state.revoked), unsigned (state.stage), unsigned (state.level), int (state.witnessTrip));
        require (wrote && ! state.revoked, "the PRE sends the test signal");
    }
    ~StoppedRig()
    {
        for (const auto& port : ports) api->detach (port.serial);
        for (const auto& port : extra) api->detach (port.serial);
        api->collectRetired();
        // The user's press: nothing of this pair is left for the POSTs of the next case.
        kirin_hypha_post_hold_note_seen (hold);
        (void) kirin_hypha_post_hold_release (hold);
        (void) kirin_hypha_post_hold_block (hold, clock.nanos(), 0, f.rate, f.frames, 0, 0, 0, 0, 0, 0);
        kirin_hypha_post_hold_destroy (hold, clock.nanos());
    }
};

inline hypha::signal_product::EndpointIdentity describedStopped (hypha::signal_product::EndpointIdentity id,
    const char* executable, const char* version, std::uint8_t wrapper)
{
    using namespace hypha::signal_product;
    auto& h = id.host;
    put (h.os, "macOS 24G720"); put (h.arch, "x86_64");
    put (h.executable, executable); put (h.version, version);
    h.deviceIdentity = 7; h.wrapper = wrapper; h.clockSource = wrapper == 2 ? 1 : 2; h.buffer = 128; h.frames = 1024;
    return id;
}

// The whole registry: unrelated POSTs that appear and leave during a run.
inline void verifyStoppedLatePost (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    using O = WitnessObservation;
    StoppedRig rig (describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1),
                    "6f1c2a4e-5555-4c8e-9d2b-0a1b2c3d4e5f");
    rig.quiet (110); rig.untilReady();
    require (rig.state.ready, "offer ready");
    require (rig.api->control (&rig.ports[1], press, rig.state.generation, 1, &rig.state), "press");
    const char* others[] { "9a8b7c6d-6666-4e5f-8a9b-1c2d3e4f5a6b", "af1c2a4e-7777-4c8e-9d2b-0a1b2c3d4e5f" };
    const auto add = [&] (int i) {
        put (rig.id.project, others[i]); put (rig.id.instance, i ? "newnoisy" : "newquiet"); rig.id.post = 1;
        rig.extra[i].serial = rig.api->registerEndpoint (&rig.id);
        require (rig.extra[i].serial != 0, "register an unrelated POST");
    };
    rig.awaitSignal();
    add (0);
    rig.quiet (3);
    rig.api->detach (rig.extra[0].serial); rig.extra[0] = {};
    rig.quiet (2);
    add (0);
    rig.quiet (2);
    require (! rig.state.revoked, "quiet POSTs that come and go do not stop the run");
    // A host with its own readback does not care what happens to the book.
    Word ignored {};
    (void) kirin_hypha_product_confirmed_buffer_v1 (confirmed_buffer::opWithdraw, nullptr, &ignored,
                                                    sizeof (confirmed_buffer::Request));
    rig.quiet (2);
    require (! rig.state.revoked, "a change in the book does not stop a host that reads its own buffer");
    add (1);
    rig.block (O::quiet, O::heard);
    rig.quiet (1);
    require (rig.state.revoked && rig.state.witnessTrip == O::heard,
             "a newcomer that hears sound while the signal is out reports the leak");
}

// A device buffer confirmed again: the pair that stands on the old one writes no further block.
inline void verifyReconfirmedBlock (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    confirmed_buffer::Request choice {};
    std::strcpy (choice.project, "block-project"); std::strcpy (choice.instance, "block-post");
    std::strcpy (choice.executable, "Cubase14");
    choice.prepare = 3; choice.rate = 48000; choice.pid = id.process; choice.post = 1;
    choice.wrapper = 2; choice.windows = 1; choice.frames = 512;
    const auto book = [&] (unsigned op, Word now) {
        Word identity {};
        choice.now = now;
        (void) kirin_hypha_product_confirmed_buffer_v1 (op, &choice, &identity, sizeof (choice));
        return identity;
    };
    struct As { As() { confirmed_buffer::testBookHost = "Logic Pro"; }
                ~As() { confirmed_buffer::testBookHost = nullptr; } } asBookHost;
    auto described = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    (void) book (confirmed_buffer::opConfirm, 1);
    described.host.deviceIdentity = book (confirmed_buffer::opPeek, 1);
    require (described.host.deviceIdentity != 0, "a confirmed buffer");
    StoppedRig rig (described, "cd8b7c6d-9999-4e5f-8a9b-1c2d3e4f5a6b");
    rig.pressAndSound();
    (void) book (confirmed_buffer::opPeek, 1);
    rig.quiet (1);
    require (rig.wrote && ! rig.state.revoked, "reading the book changes nothing");
    (void) book (confirmed_buffer::opConfirm, 2); // the same size again
    rig.block (WitnessObservation::quiet, WitnessObservation::quiet);
    require (! rig.wrote && rig.state.revoked, "no test signal in the block after a confirmation");
    (void) book (confirmed_buffer::opWithdraw, 1);
}

// A confirmation replaced while the message thread cannot read is a change, not
// "temporarily unreadable": the pair built on the old value ends at once.
inline void verifyReplacedBufferChoice (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    hypha::tests::ProductTestClock clock;
    confirmed_buffer::Request choice {};
    std::strcpy (choice.project, "choice-project"); std::strcpy (choice.instance, "choice-post");
    std::strcpy (choice.executable, "Cubase14");
    choice.prepare = 3; choice.rate = 48000; choice.pid = id.process; choice.post = 1;
    choice.wrapper = 2; choice.windows = 1; choice.frames = 512;
    const auto confirm = [&] {
        Word identity {};
        choice.now = clock.nanos();
        require (kirin_hypha_product_confirmed_buffer_v1 (confirmed_buffer::opConfirm, &choice,
            &identity, sizeof (choice)) == 512, "confirm the buffer");
        require (kirin_hypha_product_confirmed_buffer_v1 (confirmed_buffer::opPeek, &choice,
            &identity, sizeof (choice)) == 512 && identity != 0, "peek names the choice");
        return identity;
    };
    auto& h = id.host;
    put (h.os, "macOS 24G720"); put (h.arch, "x86_64");
    put (h.executable, "Logic Pro"); put (h.version, "AUHostVersion 0x000c0400");
    h.wrapper = 1; h.clockSource = 2; h.buffer = 512; h.frames = 1024;
    h.deviceIdentity = confirm();
    const char* project = "ba8b7c6d-8888-4e5f-8a9b-1c2d3e4f5a6b";
    ProductEndpoint pre, post;
    auto preId = id, postId = id;
    put (preId.project, project); put (preId.instance, "choicepre"); preId.post = 0;
    put (postId.project, project); put (postId.instance, "choicepost"); postId.post = 1;
    RunSpec spec {};
    spec.plan = spec.revision = spec.automatic = 1; spec.pair = 1;
    put (spec.project, project); put (spec.preId, "choicepre");
    pre.service (preId, nullptr);
    post.service (postId, &spec);
    pre.service (preId, nullptr);
    Status state {};
    require (post.inspectCurrent (state) && state.available && ! state.revoked
             && post.currentActionGeneration() != 0, "pair built on the confirmed buffer");
    post.keepThroughUnreadable();
    require (post.inspectCurrent (state) && ! state.revoked, "unreadable alone keeps the pair");
    confirm(); // the same size again is a new confirmation
    post.keepThroughUnreadable();
    require (! post.inspectCurrent (state) || state.revoked, "a replaced confirmation ends the pair at once");
    require (post.currentActionGeneration() == 0 && ! post.controlReady(), "nothing starts on the old value");
    require (kirin_hypha_product_confirmed_buffer_v1 (confirmed_buffer::opWithdraw, nullptr, nullptr, sizeof (choice)) == 1,
             "leave no confirmation behind");
}
