#pragma once
// Exercise the same registry, permissions and callback clocks used by the
// plugin. The two AUTO offers have different PREs and four storage UUIDs.
#include "StoppedWitnessLateCases.h"
#include "StoppedTakeLossCases.h"
#include "StoppedStallCases.h"
#include "StoppedCrowdCases.h"
#include "StoppedReobserveCases.h"
#include "StoppedCheckPressCases.h"
#include "PostReturnPcmCases.h"
#include "H799NativeEntryCases.h"
#include "MissingReturnCases.h"
#include "N1735EndingNativeCases.h"
#include "N1870SlowStageNativeCases.h"
#include "N1870StageEndCases.h"
#include "H757PostReturnFadeTest.h"
#if ! defined (KIRIN_HYPHA_U07Q)
 #include "AutoCardOpensCases.h"
#endif
#include "StoppedBuildMismatchNoticeCases.h"
#include "OwnPluginClocksCases.h"
#include "StoppedWitnessArmedCases.h"
void verifyStoppedRegistryRace (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    hypha::tests::ProductTestClock clock;
    const auto* api = kirin_hypha_product_signal_v1();
    auto& h = id.host;
    // The offers name a certified DAW; publication compares it with this process (StoppedTestHost:
    // macOS's Audio Unit helper, where Logic runs on Apple silicon).
    put (h.os, "macOS 24G720");
    put (h.arch, "x86_64");
    put (h.executable, "Logic Pro");
    put (h.version, "AUHostVersion 0x000c0400");
    h.deviceIdentity = 7;
    h.wrapper = 1; h.clockSource = 2; h.buffer = 128; h.frames = 1024;
    const char* projects[] { "6f1c2a4e-1111-4c8e-9d2b-0a1b2c3d4e5f", "9a8b7c6d-2222-4e5f-8a9b-1c2d3e4f5a6b",
                             "af1c2a4e-3333-4c8e-9d2b-0a1b2c3d4e5f", "ba8b7c6d-4444-4e5f-8a9b-1c2d3e4f5a6b" };
    const char* instances[] { "771a0651", "44f0aa12", "abcdee13", "abcdff14" };
    EndpointLease ports[4] {};
    for (int i = 0; i < 4; ++i)
    {
        put (id.project, projects[i]); put (id.instance, instances[i]);
        id.post = static_cast<std::uint8_t> (i % 2);
        ports[i].serial = api->registerEndpoint (&id);
        require (ports[i].serial != 0, "register independent PRE/POST");
    }
    for (int i : {0, 2})
    {
        RunSpec spec {};
        spec.plan = spec.revision = spec.automatic = 1; spec.pair = ports[i].serial;
        put (spec.project, projects[i]); put (spec.preId, instances[i]);
        require (api->preparePair (ports[i+1].serial, &spec) != 0, "prepare both passive AUTO offers");
        for (int p : {i, i+1})
            require (api->acquireTrial (ports[p].serial, &ports[p]) && api->publish (&ports[p]), "publish trial");
    }
    NativeBlockFacts f {};
    f.prepare = h.prepare; f.positionValid = f.transport = f.recording = 1;
    f.position = 4800; f.render = 96000; f.source = h.clockSource; f.wrapper = h.wrapper;
    f.channels = h.channels; f.rate = h.rate; f.frames = h.frames; f.precision = h.precision;
    Status state[2] {};
    std::array<float,1024> left {}, right {};
    for (int block = 0; block < 110; ++block)
    {
        f.tick = clock.nanos();
        for (int i : {1,3})
            api->observeInput (ports[i].serial, api->witnessIndex (ports[i].serial), &f,
                               static_cast<std::uint8_t> (WitnessObservation::quiet));
        for (auto& port : ports)
            require (!(api->process32 (&port,&f,left.data(),right.data()) & revoked), "passive stopped callback");
        for (int i : {0,1})
            require (api->control (&ports[2*i+1],inspect,0,0,&state[i]), "inspect both offers");
        clock.advanceBlock (1024,48000); f.render += 1024;
    }
    require (state[0].ready && state[1].ready, "both independent offers ready before either press");
    std::promise<void> start;
    const auto gate = start.get_future().share();
    const auto begin = [&] (int i) {
        gate.wait();
        Status reply {};
        return api->control (&ports[2*i+1],press,state[i].generation,1,&reply) != 0;
    };
    auto first = std::async (std::launch::async,begin,0);
    auto second = std::async (std::launch::async,begin,1);
    start.set_value();
    const bool one = first.get();
    require (one != second.get(), "registry must admit exactly one simultaneous press");
    auto& winner = ports[one ? 1 : 3];
    auto& denied = ports[one ? 3 : 1];
    Status busy {};
    require (api->control (&denied,inspect,0,0,&busy) && !busy.ready && busy.otherMeasurement,
             "second POST receives a specific wait reason");
    f.tick = clock.nanos();
    api->observeInput (denied.serial,api->witnessIndex (denied.serial),&f,
                       static_cast<std::uint8_t> (WitnessObservation::heard));
    api->collectRetired();
    Status hit {};
    require (api->control (&winner,inspect,0,0,&hit) && hit.witnessTrip == WitnessObservation::heard,
             "a different stored project can witness a leak");
    require (hit.revoked, "leak withdraws winner");
    for (const auto& port : ports) api->detach (port.serial);
    api->collectRetired();
}

void verifyStoppedMeasurementScope()
{
    hypha::signal_measure::test::testH757ReturnFade();
    using namespace hypha::signal_product;
    using O = WitnessObservation;
    EndpointIdentity a {}, z {}, w {};
    a.process = z.process = w.process = 22;
    z.post = w.post = 1;
    std::strcpy (a.project, "aaaaaaaa-0000-0000-0000-000000000001");
    std::strcpy (z.project, "bbbbbbbb-0000-0000-0000-000000000002");
    std::strcpy (w.project, "cccccccc-0000-0000-0000-000000000003");
    // A POST can receive input before the device buffer is known. It has
    // no right to start a trial, but the registry still needs its monitor.
    const auto* api = kirin_hypha_product_signal_v1();
    EndpointIdentity passivePost = w;
    passivePost.host.prepare = passivePost.host.clockEpoch = 1;
    passivePost.host.frames = 480;
    passivePost.host.wrapper = 2;
    passivePost.host.channels = 2;
    passivePost.host.precision = 32;
    passivePost.host.rate = 48000;
    passivePost.host.clockSource = 1;
    std::strcpy (passivePost.instance, "passive");
    std::strcpy (passivePost.build, HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE ":" JucePlugin_VersionString);
   #if JUCE_WINDOWS
    passivePost.process = static_cast<std::uint32_t> (_getpid());
   #else
    passivePost.process = static_cast<std::uint32_t> (getpid());
   #endif
    const auto passiveToken = api->registerEndpoint (&passivePost);
    EndpointLease noLease {};
    require (passiveToken && api->witnessIndex (passiveToken) != WitnessBank::missing
        && !api->acquireTrial (passiveToken, &noLease), "unconfirmed buffer permits observation only");
    api->detach (passiveToken);
    const StoppedTestHost describedDaw;
    verifyStoppedBuildMismatchNotice (passivePost);
    verifyStoppedRegistryRace (passivePost);
    verifyArmedWitnessGate (passivePost);
    verifyStoppedLatePost (passivePost);
    verifyLateCallbackAndLostTake (passivePost);
    verifyStalledWindow (passivePost);
    verifyPostReturnCases (passivePost);
    verifyMissingReturnCases (passivePost);
    verifyH799NativeEntryMatrix (passivePost);
    if (std::getenv ("KIRIN_N1860_NATIVE")) verifyN1860AutoOwnerHandoff (passivePost);
    verifyN1735EndingNativeMatrix (passivePost);
    verifyCrowdedSessionKeepsMeasuring (passivePost);
    verifyCheckPressKeepsStopReason();
    verifyThirdTrackBlockSize (passivePost);
    verifyThirdTrackStillEnds (passivePost);
    verifyThirdTrackPairsAfterReobserve (passivePost);
    verifyN1870StageEnds (passivePost);
    if (std::getenv ("KIRIN_N1870_STRICT")) verifyN1870SlowStageNative (passivePost);
    verifyReconfirmedBlock (passivePost);
    verifyReplacedBufferChoice (passivePost);
    verifyUnreadWitnesses (a, z, w);
    passivePost.post = 0;
    require (!api->registerEndpoint (&passivePost), "an unqualified PRE cannot register");
    passivePost.post = 1;
    verifyOwnPluginClocks (passivePost);
    passivePost.post = 0;
    WitnessBank bank;
    WitnessBank::Group g;
    const auto key = bank.install (3);
    const auto other = bank.install (4);
    NativeBlockFacts f {};
    f.tick = 1000000000; f.prepare = 1; f.positionValid = 1;
    f.source = 2; f.frames = 480; f.transport = 1; f.recording = 1;
    // [B-12364] a silence proof carries its shape; a block without it proves nothing.
    f.wrapper = 1; f.rate = 48000; f.channels = 2; f.precision = 32;
    addStoppedObserver (g, a, z, 2, z, {bank.install (2),2});
    require (g.observed.empty() && bank.current (g,f.tick) == O::unobserved, "own POST is not a witness");
    auto saved = w;
    std::strcpy (saved.project, z.project);
    addStoppedObserver (g, a, z, 2, saved, {key,3});
    addStoppedObserver (g, a, z, 2, saved, {other,4});
    bank.observe ({key,3},f,O::quiet);
    bank.observe ({other,4},f,O::quiet);
    require (g.observed.size()==2 && bank.pin (g), "pin both POSTs saved with this pair");
    f.tick+=10000000; f.render+=480;
    bank.observe ({key,3},f,O::heard);
    bank.observe ({other,4},f,O::quiet);
    require (bank.observation (g,480,960,f.tick)==O::heard, "one POST heard the mark");
    f.tick+=10000000; f.render+=480;
    bank.observe ({key,3},f,O::quiet);
    bank.observe ({other,4},f,O::quiet);
    require (bank.current (g,f.tick)==O::heard, "one hit remains a leak after later quiet callbacks");
    bank.remove ({key,3});
    require (bank.current (g,f.tick)==O::invalid, "lost witness cannot become an empty group");

    // A working session: other tracks' POSTs, one idle, one with its own sound.
    hypha::tests::ProductTestClock wall;
    WitnessBank::Group session;
    const auto quiet = bank.install (5), noisy = bank.install (6), idle = bank.install (7);
    for (auto entry : { WitnessBank::Key { quiet,5 }, WitnessBank::Key { noisy,6 }, WitnessBank::Key { idle,7 } })
        addStoppedObserver (session, a, z, 2, w, entry);
    require (session.observed.empty() && session.others.size() == 3, "another project only reports a leak");
    NativeBlockFacts s = f;
    s.render = 96000;
    const auto play = [&] (O first, O second) {
        s.tick = wall.nanos();
        bank.observe ({quiet,5},s,first);
        bank.observe ({noisy,6},s,second);
        wall.advanceBlock (480,48000); s.render += 480;
    };
    for (int i = 0; i < 12; ++i) play (O::quiet, O::heard);
    require (bank.pin (session) && bank.current (session, wall.nanos()) == O::unobserved,
             "a noisy or idle track does not block the measurement");
    for (int i = 0; i < 12; ++i) play (O::quiet, O::heard);
    bank.remove ({idle,7});
    require (bank.current (session, wall.nanos()) == O::unobserved, "nor does its own sound or removal later");
    play (O::heard, O::heard);
    play (O::quiet, O::heard);
    require (bank.current (session, wall.nanos()) == O::heard, "a quiet track that then hears sound is a leak");

    StoppedOwner owner;
    std::mutex registry;
    std::promise<void> start;
    auto gate = start.get_future().share();
    auto press = [&] (Word run) {
        gate.wait();
        std::lock_guard<std::mutex> lock (registry);
        return owner.press (run, f.tick, [] {return true;});
    };
    auto first = std::async (std::launch::async, press, 8);
    auto second = std::async (std::launch::async, press, 9);
    start.set_value();
    const bool won = first.get();
    require (won != second.get(), "simultaneous AUTO / SIGNAL must have one winner");
    owner.advance (won ? 8 : 9,10,f.tick);
    require (owner.blocks (11) && !owner.blocks (10), "reserve the next safety stage");
    owner.advance (10,0,f.tick);
    require (!owner.blocks (11) && !owner.press (11,f.tick,[]{return false;}) && !owner.blocks (12),
             "detach and refused start both leave the registry available");
    owner.press (12,f.tick,[]{return true;});
    bool revoked = false;
    owner.expire (f.tick + unreadableGraceNs,[&](Word run){revoked = run==12;});
    require (!revoked && owner.blocks (11), "a stalled DAW window keeps its own reservation");
    owner.expire (f.tick + inFlightGraceNs,[&](Word run){revoked = run==12;});
    require (revoked && !owner.blocks (11), "expired owner revoked before another press");
}
