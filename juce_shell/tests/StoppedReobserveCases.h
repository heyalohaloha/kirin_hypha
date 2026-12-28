#pragma once
#include <cstdio>
#include <functional>
#include <memory>
// Logic 2026-12-25 13:22: a stopped AUTO ended with "the PRE and POST pair changed"
// after 248 s without a single action of the user. A Hypha on another track is a
// required witness of the run, and Logic changes the size of a track's callbacks on
// its own (1024 and 128). Included by StoppedMeasurementScope.h after StoppedCrowdCases.h.

// A real endpoint of a third track, driven as its plug-in drives it: blocks on the
// render timeline the pair uses, and a window tick that reads what those blocks showed.
struct ThirdTrack
{
    using Word = hypha::signal_product::Word;
    hypha::signal_product::ProductEndpoint e;
    hypha::signal_product::EndpointIdentity id;
    int frames { 1024 };
    bool dropOne {}; // the DAW skips one callback: an audio interval nobody observed
    enum class Once { none, playing, recording, offline, bypass };
    Once once { Once::none }; // one callback in this state, then stopped again: only the clock epoch is new
    std::function<void (hypha::signal_product::EndpointIdentity&)> alter; // what else differs at the next ticks
    float out {};
    // The same track may carry a POST after its PRE, with an offer of its own.
    std::unique_ptr<hypha::signal_product::ProductEndpoint> post;
    hypha::signal_product::EndpointIdentity postId;
    hypha::signal_product::RunSpec spec {};

    void addPost (const char* instance)
    {
        using namespace hypha::signal_product;
        post = std::make_unique<ProductEndpoint>();
        postId = id; put (postId.instance, instance); postId.post = 1;
        spec.plan = spec.revision = spec.automatic = 1; spec.pair = 1;
        std::memcpy (spec.project, id.project, sizeof (spec.project));
        std::memcpy (spec.preId, id.instance, sizeof (spec.preId));
    }

    void block (hypha::tests::ProductTestClock& clock, std::int64_t render)
    {
        using namespace hypha;
        const int count = 1024 / frames;
        const auto now = clock.nanos();
        out = 0;
        for (int k = 0; k < count; ++k)
        {
            if (std::exchange (dropOne, false)) continue;
            juce::AudioBuffer<float> pcm (id.host.channels, frames);
            pcm.clear();
            HostProcessClock at {};
            at.hasPosition = true; at.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE; at.positionSamples = 4800;
            at.auxiliary = { render + std::int64_t (k) * frames, static_cast<AuxiliaryClockSource> (id.host.clockSource), true };
            signal_product::LastPre tail {};
            const bool isPost = id.post != 0;
            const auto state = std::exchange (once, Once::none);
            e.process (pcm, at, now - Word (count - 1 - k), id.host.prepare, id.host.rate, id.host.wrapper, isPost,
                       pcm.getNumChannels(), state == Once::playing ? 2 : 1, state == Once::offline,
                       state == Once::bypass, false, state == Once::recording, isPost ? nullptr : &tail);
            if (! isPost) e.finishPre (tail);
            out = std::max (out, pcm.getMagnitude (0, frames));
            if (post != nullptr)
                post->process (pcm, at, now - Word (count - 1 - k), postId.host.prepare, postId.host.rate,
                               postId.host.wrapper, true, pcm.getNumChannels(), 1, false, false, false, false, nullptr);
        }
    }
    // An unread tick is waited out by the controller: the endpoint is not served then.
    static bool readHost (hypha::signal_product::ProductEndpoint& end, hypha::signal_product::EndpointIdentity& known,
                          Word now)
    {
        hypha::signal_product::HostEvidence h {};
        if (! end.passiveBlocks.read (h, now)) return false;
        known.host.prepare = h.prepare; known.host.clockEpoch = h.clockEpoch; known.host.frames = h.frames;
        end.observedHostAt (now);
        return true;
    }
    void tick (hypha::tests::ProductTestClock& clock)
    {
        const auto now = clock.nanos();
        if (readHost (e, id, now))
        {
            auto told = id;
            if (alter) alter (told);
            e.service (told, nullptr);
            e.collect();
        }
        if (post != nullptr && readHost (*post, postId, now))
        {
            post->service (postId, &spec);
            post->collect();
            if (readHost (e, id, now)) e.service (id, nullptr);
        }
    }
};

// One started AUTO pair, and the third track registered before the pair was prepared.
struct ThirdTrackScene
{
    using Cause = hypha::signal_product::wait_cause::Cause;
    hypha::tests::ProductTestClock clock;
    ThirdTrack other;
    std::unique_ptr<StalledEndpoints> pair;
    hypha::signal_product::Word action {};

    ThirdTrackScene (const hypha::signal_product::EndpointIdentity& base, int number,
                     const std::function<void (hypha::signal_product::EndpointIdentity&)>& shape = {},
                    bool withPost = false)
    {
        using namespace hypha::signal_product;
        const auto project = "3f1c2a4e-cccc-4c8e-9d2b-0a1b2c3d" + juce::String::toHexString (0x7000 + number).paddedLeft ('0', 4);
        other.id = base;
        put (other.id.project, project); put (other.id.instance, "thirdtrk" + juce::String (number)); other.id.post = 0;
        if (shape) shape (other.id);
        if (withPost) other.addPost ("thirdpost");
        for (int i = 0; i < 6; ++i)
        {
            if (i >= 2) other.tick (clock);
            other.block (clock, 96000 - (6 - i) * 1024);
            clock.advanceBlock (1024, 48000);
        }
        pair = std::make_unique<StalledEndpoints> (base, project.toRawUTF8(), false, &clock);
    }
    void round (int i)
    {
        if (i % 5 == 0) { other.tick (clock); pair->tick(); }
        other.block (clock, pair->render);
        pair->block();
        clock.advanceBlock (1024, 48000);
    }
    void rounds (int count) { for (int i = 0; i < count; ++i) { stoppedRealTime(); round (i); } }
    void start()
    {
        pair->through = true;
        for (int i = 0; i < 115; ++i) round (i);
        pair->untilPressable ([this] (int i) { round (i); });
        require (pair->wasReady && pair->press (1), "a third-track scene starts AUTO");
        for (int i = 0; i < 600 && pair->preOut == 0.0f && ! pair->wasRevoked; ++i)
        {
            stoppedRealTime();
            round (i);
        }
        require (pair->preOut > 0.0f && ! pair->wasRevoked, "and its test signal starts");
        action = pair->post.currentUserActionId();
        require (action != 0, "the run has a name");
    }
    // Why the started run ended; none while it goes on.
    Cause ended() const { return hypha::signal_product::wait_cause::endBook.find (action); }
    ~ThirdTrackScene() { if (pair != nullptr) (void) pair->post.releaseOutput(); }
};

inline bool thirdTrackKeeps (const char* what, ThirdTrackScene& scene)
{
    const auto cause = scene.ended();
    std::printf ("third track, %s: %s (%s)\n", what,
                 cause == ThirdTrackScene::Cause::none ? "the run goes on" : "the run ended",
                 hypha::signal_product::wait_cause::word (cause));
    std::fflush (stdout);
    return cause == ThirdTrackScene::Cause::none;
}

// The third track's DAW only changed how large its callbacks are.
inline void verifyThirdTrackBlockSize (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    const auto described = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    bool sizeKept = false, epochKept = false;
    {
        ThirdTrackScene scene (described, 1);
        scene.start();
        scene.other.frames = 128;
        scene.rounds (40);
        sizeKept = thirdTrackKeeps ("1024 to 128 frames", scene);
    }
    {
        // Back again before the window looked: only the clock epoch differs.
        ThirdTrackScene scene (described, 2);
        scene.start();
        scene.other.frames = 128; scene.round (1);
        scene.other.frames = 1024; scene.round (1);
        scene.rounds (40);
        epochKept = thirdTrackKeeps ("a new clock epoch only", scene);
    }
    require (sizeKept, "another track's Hypha changing its block size keeps the run");
    require (epochKept, "another track's Hypha with only a new clock epoch keeps the run");
}

// What must still end the run, one at a time.
inline void verifyThirdTrackStillEnds (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    using Cause = wait_cause::Cause;
    auto described = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    described.route = 1; described.topology = 5;
    int number = 10;
    const auto ends = [&] (const char* what, Cause expected, const std::function<void (ThirdTrack&)>& happens,
                           const std::function<void (EndpointIdentity&)>& shape = {}) {
        ThirdTrackScene scene (described, number++, shape);
        scene.start();
        happens (scene.other);
        scene.rounds (40);
        (void) thirdTrackKeeps (what, scene);
        require (scene.ended() == expected, what);
    };
    // One callback nobody observed, with the size change that used to end the run by itself.
    ends ("a skipped block beside a new size", Cause::witness,
          [] (ThirdTrack& t) { t.frames = 128; t.dropOne = true; });
    // One callback in another state between stopped ones, at the same size: the identity differs only
    // in its clock epoch, so the third track stays registered and its witness alone ends the run.
    ends ("one played callback", Cause::witness, [] (ThirdTrack& t) { t.once = ThirdTrack::Once::playing; });
    ends ("one recorded callback", Cause::witness, [] (ThirdTrack& t) { t.once = ThirdTrack::Once::recording; });
    ends ("one offline callback", Cause::witness, [] (ThirdTrack& t) { t.once = ThirdTrack::Once::offline; });
    ends ("one bypassed callback", Cause::witness, [] (ThirdTrack& t) { t.once = ThirdTrack::Once::bypass; });
    const auto master = [] (EndpointIdentity& other) { other.post = 1; other.route = 2; };
    ends ("the master changing its block size", Cause::peersChanged, [] (ThirdTrack& t) { t.frames = 128; }, master);
    const auto identity = [&] (const char* what, void (*change) (EndpointIdentity&)) {
        ends (what, Cause::peersChanged, [change] (ThirdTrack& t) { t.alter = change; });
    };
    identity ("another device buffer", [] (EndpointIdentity& x) { x.host.buffer = 256; });
    identity ("another device", [] (EndpointIdentity& x) { x.host.deviceIdentity = 8; });
    identity ("another host version", [] (EndpointIdentity& x) { put (x.host.version, "AUHostVersion 0x000c0500"); });
    identity ("another precision", [] (EndpointIdentity& x) { x.host.precision = 64; });
    identity ("another route", [] (EndpointIdentity& x) { x.route = 0; x.topology = 0; });
    identity ("another topology", [] (EndpointIdentity& x) { x.topology = 9; });
    identity ("another instance", [] (EndpointIdentity& x) { put (x.instance, "thirdother"); });
    identity ("another project", [] (EndpointIdentity& x) { put (x.project, "3f1c2a4e-cccc-4c8e-9d2b-0a1b2c3dffff"); });
    identity ("another role", [] (EndpointIdentity& x) { x.post = 1; });
    identity ("a new preparation", [] (EndpointIdentity& x) { ++x.host.prepare; });
    ends ("its DAW releasing the audio", Cause::peersChanged,
          [] (ThirdTrack& t) { t.e.invalidateForNativeRelease (Cause::formatChange); });

    // PRE and POST of different builds refuse each other, as before.
    const auto* bridge = kirin_hypha_product_signal_v1();
    require (valid (bridge) && bridge->abiVersion == 3 && bridge->reobserve != nullptr, "bridge version 3");
    auto older = *bridge; older.abiVersion = 2;
    require (! valid (&older), "an older bridge version is refused");
    older = *bridge; older.structSize -= sizeof (older.reobserve);
    require (! valid (&older), "a bridge without the new entry is refused");
}

// After the rewrite the other track's own pair still selects its PRE, at the new size.
inline void verifyThirdTrackPairsAfterReobserve (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    const auto described = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    ThirdTrackScene scene (described, 30, {}, true);
    scene.start();
    scene.other.frames = 128;
    scene.rounds (40);
    require (thirdTrackKeeps ("a PRE and a POST with its own offer at 128 frames", scene),
             "a whole other pair changing its block size keeps the run");
    auto render = scene.pair->render;
    (void) scene.pair->post.releaseOutput();
    scene.pair.reset();
    ThirdTrack& other = scene.other;
    Word sequence = 0;
    Status state {};
    bool sounded = false, measured = false;
    for (int i = 0; i < 4000 && ! measured; ++i)
    {
        stoppedRealTime();
        if (i % 5 == 0)
        {
            other.tick (scene.clock);
            if (StalledEndpoints::pressOffer (*other.post, state, sequence + 1)) ++sequence;
        }
        other.block (scene.clock, render);
        render += 1024;
        scene.clock.advanceBlock (1024, 48000);
        sounded = sounded || other.out > 0.0f;
        NativeResult receipt {};
        measured = other.post->takeResult (receipt) && receipt.receipt != 0;
    }
    std::printf ("third track, its own pair after the rewrite: sound %d, result %d\n", int (sounded), int (measured));
    require (sequence == 2, "the new pair needs both presses");
    require (sounded && measured, "the rewritten PRE is selected, paired and measured");
    (void) other.post->releaseOutput();
}
