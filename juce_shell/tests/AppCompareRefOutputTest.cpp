#include "AppCompareRefFixture.h"
#include "AppCompareSwitchFixture.h"
#include "AppCompareSignalAgeFixture.h"
#include "AppNativeDeadline.h"
#include "PostAppFirstMatchQueueTest.h"
#include "AppRematchEpochTest.h"
#include "PostAppInPlaceMatchContract.h"
#include "AppRematchWaitTest.h"
#include "../src/app_compare/PostHelperRefCommands.h"
#include "../src/app_compare/PostHelperProcessorPort.h"
#include "../src/app_compare/PostHelperAudioIngress.h"
#include "../src/app_compare/PostHelperAudioFraming.h"
#include "../src/app_compare/PostHelperAudioFormatAgreement.h"
#include "../src/app_compare/PostHelperAudioLease.h"
#include "../src/app_compare/PostHelperAReturnWitness.h"
#include "../tools/app_compare_mac/TapWireAdapter.h"
#include <iostream>
#include <thread>

namespace
{
bool dawRematchCollectsWithoutChangingOutput()
{
    using namespace hypha::app_compare;
    namespace f = hypha::tests::app_ref;
    constexpr auto normal = RefOutput::Callback {true, false, false, false, false, 0};
    constexpr int frames = f::frames * 2;
    RefOutput route;
    // As the product arms it: a gap drops the held sound and the stream goes on.
    if (! route.armQuiescent ({f::identity,48000,1,f::stereo,100000000,true}, f::epoch, true)) return false;
    std::array<float,frames> left {}, right {};
    float* pcm[] {left.data(), right.data()};
    const float* input[] {left.data(), right.data()};
    std::uint64_t tick = 1000000000, first = 0, seq = 1;
    const auto push = [&](bool begin = false) {
        const auto ok = f::pushSized (route,seq++,first,tick,frames,0,0,false,begin,true);
        tick += 2666667;
        first += frames;
        return ok;
    };
    if (! push (true)) return false;
    route.publishMatch (planMatch ({-23,-8,100,100,f::epoch},{-23,-8,100,100,f::epoch},f::epoch));
    route.select (true);
    route.chooseApp (false);
    route.select (false);
    left[0] = 0.00005f; right[0] = -0.00005f; // a match that stands, fresh App material, a quiet DAW block
    route.noteDAW (input,2,frames,true);
    if (route.dawSignal()) return false;
    if (route.requestExistingMatch (f::epoch, tick)) return false; // preceding selection's receipt
    if (! push() || route.requestExistingMatch (f::epoch, tick + 100000000)) return false;
    if (! route.requestExistingMatch (f::epoch, tick) || route.wantsApp() || route.matchPercent() != 100) return false;
    PostAppMatch worker (f::epoch, {});
    (void) worker.service (route, {});
    if (! route.wantsMatchInput()) return false;
    auto* queue = route.matchInput (f::epoch);
    if (! queue) return false;
    int fresh = 0;
    for (int i = 0; i < 3900 && fresh < 480000; ++i)
    {
        for (int k = 0; k < frames; ++k)
            left[k] = 0.2f * std::sin (6.283185307179586f * float ((first + k) % 96u) / 96.f);
        right = left;
        const auto leftBefore = left, rightBefore = right;
        const auto outputTime = tick;
        std::uint64_t stamp = 99;
        if (! push() || route.render (pcm,2,frames,48000,outputTime,normal,[] {},&stamp)
            || stamp || std::memcmp (left.data(), leftBefore.data(), sizeof left) != 0
            || std::memcmp (right.data(), rightBefore.data(), sizeof right) != 0) return false;
        if (fresh == 48000)
        {
            const auto progress = route.rematchProgress (f::epoch).percent;
            const auto before = left;
            tick += 150000000;
            if (!progress || route.render (pcm,2,frames,48000,tick,normal,[] {})
                || left != before || right != before || worker.service (route,{}) != PostAppMatch::Result::matched
                || route.rematchProgress (f::epoch).percent != progress) return false;
        }
        fresh += frames;
        // The match that stands is complete all the time; the new one has its own count.
        (void) worker.service (route, {});
        if (queue->overflow() || route.matchPercent() != 100
            || route.rematchProgress (f::epoch).percent != (fresh < 480000 ? fresh / 4800 : 0)) return false;
    }
    if (fresh != 480000 || route.matchPercent() != 100 || route.wantsApp() || route.observedOutputEpoch()) return false;
    const auto measured = route.initialMatchDisplay (f::epoch);
    if (! measured.known || measured.acceptedTicksPerSource != 100
        || std::abs (measured.baseGainDb) < 1.f) return false;
    route.chooseApp (true);
    route.select (true);
    const auto outputTime = tick;
    return push() && route.render (pcm,2,frames,48000,outputTime,normal,[] {})
        && route.observedOutputEpoch() == f::epoch;
}

// Exercise the same epoch reader used by the UI while the one ingress owner rearms.
bool uiEpochReadWhileWorkerRearms()
{
    using namespace hypha::app_compare;
    namespace fixture = hypha::tests::app_ref;
    RefOutput route;
    const auto format = RefOutput::Format {
        fixture::identity, 48000, 1, fixture::stereo, 100000000
    };
    if (! route.armQuiescent (format, 1)) return false;
    std::atomic<bool> sampled { false }, done { false }, wrong { false };
    std::atomic<std::uint64_t> latest { 1 };
    std::thread ui ([&] {
        do
        {
            const auto expected = latest.load (std::memory_order_acquire);
            (void) route.armedForIngress (expected);
            if (expected > 1 && route.armedForIngress (expected - 1)) wrong.store (true);
            if (route.armedForIngress (0)) wrong.store (true);
            sampled.store (true, std::memory_order_release);
        } while (! done.load (std::memory_order_acquire));
    });
    while (! sampled.load (std::memory_order_acquire)) std::this_thread::yield();
    bool success = true;
    for (std::uint64_t next = 2; next != 129; ++next)
    {
        route.stop();
        auto rearmed = format;
        rearmed.id.generation += next - 1; // a new arm needs a fresh transport identity, too
        if (! route.armQuiescent (rearmed, next) || ! route.armedForIngress (next))
        {
            success = false;
            break;
        }
        latest.store (next, std::memory_order_release);
    }
    done.store (true, std::memory_order_release);
    ui.join();
    return success && ! wrong.load();
}

#include "AppCompareSnapshotContract.h"

constexpr bool productFormatOnly()
{
    namespace f = hypha::tests::app_ref;
    namespace app = hypha::app_compare;
    constexpr app::PostHelperHello hello {app::PostHelperHelloKind::offer, f::epoch,
                                          f::identity.sessionLow, f::identity.sessionHigh};
    constexpr app::PostHelperAudioFormatOffer expected {f::epoch, f::identity, 48000, 1, f::stereo};
    auto changed = expected;
    ++changed.identity.formatGeneration;
    if (app::agreePostHelperAudioFormat(hello, changed, expected, 1000).rateHz != 0)
        return false;
    changed = expected;
    changed.rateHz = 44100;
    if (app::agreePostHelperAudioFormat(hello, changed, expected, 1000).rateHz != 0)
        return false;
    const auto armed = app::agreePostHelperAudioFormat(hello, expected, expected, 1000);
    return armed.maximumAgeNs == 1000
        && app::stillMatchesPostHelperAudioFormat(armed, f::epoch, expected, 1000)
        && ! app::stillMatchesPostHelperAudioFormat(armed, f::epoch, changed, 1000)
        && ! app::stillMatchesPostHelperAudioFormat(armed, f::epoch, expected, 999)
        && ! app::stillMatchesPostHelperAudioFormat(armed, f::epoch + 1, expected, 1000);
}
static_assert(productFormatOnly());

constexpr bool productLease()
{
    using Lease = hypha::app_compare::PostHelperAudioLease;
    using namespace std::chrono_literals;
    Lease lease;
    constexpr Lease::Time start {};
    if (! lease.start(7, start) || lease.start(8, start)
        || lease.forwarded(6, start + 700ms) || lease.isLive(7, start + 750ms)
        || ! lease.forwarded(7, start + 750ms) || ! lease.isLive(7, start + 751ms)) // quiet, then heard again
        return false;
    lease.end(7);
    if (lease.start(7, start + 751ms) || ! lease.start(8, start + 751ms))
        return false;
    lease.end(7); // an old generation can neither end nor revive the new one
    return ! lease.forwarded(7, start + 800ms) && lease.forwarded(8, start + 1500ms) && lease.isLive(8, start + 2200ms);
}
static_assert(productLease());

constexpr bool productReturnWitness()
{
    using Witness = hypha::app_compare::PostHelperAReturnWitness;
    using Output = Witness::Output;
    Witness facts;
    return facts.begin(7, 10)
        && ! facts.observe({7, 10, Output::ordinaryUnityPostA})
        && ! facts.observe({6, 11, Output::ordinaryUnityPostA})
        && ! facts.observe({7, 12, Output::unknown})
        && ! facts.corroborates(7, 12, true)
        && facts.observe({7, 13, Output::ordinaryUnityPostA})
        && facts.corroborates(7, 13, true)
        && ! facts.corroborates(7, 14, true)
        && ! facts.corroborates(7, 13, false)
        && ! facts.observe({7, 14, Output::otherOutput})
        && ! facts.corroborates(7, 14, true);
}
static_assert(productReturnWitness());

bool productFraming()
{
    using Framing = hypha::app_compare::PostHelperAudioFraming;
    namespace wire = kirin::app_compare::wire;
    Framing frame;
    using Read = Framing::Read;
    constexpr auto size = Framing::minimumPayload;
    wire::store32(frame.writeAt(), size);
    if (frame.commit(2) != Read::partial || frame.remaining() != 2
        || frame.commit(2) != Read::partial || frame.remaining() != size)
        return false;
    frame.writeAt()[0] = 0x7f;
    using namespace std::chrono_literals;
    const Framing::Time first {};
    if (frame.expired(first, first+300ms) || frame.expired(first, first+699ms)
        || !frame.expired(first, first+700ms)) return false;
    if (frame.commit(1) != Read::partial || frame.commit(size - 1) != Read::complete
        || frame.size() != size || frame.packet()[0] != 0x7f)
        return false;
    frame.clear();
    if (frame.pending() || frame.packet()[0] != 0)
        return false;
    wire::store32(frame.writeAt(), 0); // the helper's alive mark is not a frame
    if (frame.commit(4) != Read::alive || frame.pending() || frame.remaining() != 4)
        return false;
    wire::store32(frame.writeAt(), Framing::maximumPayload + 1);
    return frame.commit(4) == Read::invalid && frame.remaining() == 0;
}

bool productIngress()
{
    namespace app = hypha::app_compare;
    namespace f = hypha::tests::app_ref;
    namespace wire = kirin::app_compare::wire;
    const app::RefOutput::Format format {f::identity, 48000, 1, f::stereo, 100000000};
    const app::PostHelperHello hello {app::PostHelperHelloKind::offer, f::epoch,
                                     f::identity.sessionLow, f::identity.sessionHigh};
    constexpr std::uint64_t now = 105;
    app::RefOutput route;
    if (! route.armQuiescent(format, f::epoch))
        return false;   // Product starts idle: no synthetic audioValid state.
    route.publishMatch(app::planMatch({-23, -12, 100, 100, f::epoch},
                                     {-17, -6, 100, 100, f::epoch}, f::epoch));
    const auto levels = route.initialMatchDisplay (f::epoch);
    if (! levels.known || levels.originalDawLufs != -23.f || levels.originalAppLufs != -17.f
        || levels.acceptedTicksPerSource != 100 || std::abs (levels.baseGainDb + 6.f) > .0001f
        || route.initialMatchDisplay (f::epoch + 1).acceptedTicksPerSource != 0) return false;
    constexpr auto body = wire::audioHeaderBytes + 8;
    std::array<std::uint8_t, wire::headerBytes + body> packet {};
    if (! wire::writeEnvelope(packet.data(), packet.size(), wire::Kind::audio, f::identity, body))
        return false;
    auto* p = packet.data() + wire::headerBytes;
    wire::store64(p, 1);
    wire::store64(p + 16, now - 1);
    wire::store32(p + 24, 1);
    wire::store32(p + 28, 48000);
    wire::store32(p + 32, 8);
    wire::store32(p + 36, 1);
    p[40] = static_cast<std::uint8_t>(wire::Layout::stereoLR);
    p[41] = wire::timestampValid;
    p[42] = wire::pcmFloat32;
    wire::store32(p + wire::audioHeaderBytes, 0x3e800000u);
    wire::store32(p + wire::audioHeaderBytes + 4, 0xbf000000u);

    auto stale = hello;
    --stale.epoch;
    using Result = app::PostHelperAudioResult;
    using Permission = app::PostHelperRefCommands::CaptureAdmission;
    constexpr auto consent = Permission::userPermitted;
    app::RefOutput refused;
    if (! refused.armQuiescent(format, f::epoch)
        || app::forwardAdmittedPostHelperAudio(refused, hello, format, Permission::unknown,
                                              packet.data(), packet.size(), now) != Result::rejected
        || refused.armed() || refused.productFrameAccepted(f::epoch))
        return false;
    if (app::forwardAdmittedPostHelperAudio(route, stale, format, consent, packet.data(), packet.size(), now) != Result::inactive
        || ! route.armed() || app::forwardAdmittedPostHelperAudio(route, hello, format, consent, packet.data(), packet.size(), now) != Result::forwarded
        || ! route.productFrameAccepted(f::epoch) || route.productFrameAccepted(f::epoch + 1)
        || route.observedOutputEpoch() != 0)
        return false; // transfer alone does not select or write E
    route.select(true); // synthetic test only; not part of the forwarding path
    float left = 0.125f, right = 0.125f;
    float* channels[] { &left, &right };
    constexpr app::RefOutput::Callback ordinary {true, false, false, false, false, 0};
    if (! route.render(channels, 2, 1, 48000, now + 1, ordinary, [] {})
        || route.observedOutputEpoch() != f::epoch || left != 0.125f || right != 0.125f) // A while the delay line fills
        return false;
    route.noteHostBlockWithoutApp(); // the last block falls back to the DAW: APP was still heard
    if (route.observedOutputEpoch() != 0 || ! route.everHeard(f::epoch) || route.everHeard(f::epoch + 1)) return false;
    wire::store32(packet.data() + 44, f::identity.formatGeneration + 1);
    return app::forwardAdmittedPostHelperAudio(route, hello, format, consent, packet.data(), packet.size(), now + 2) == Result::rejected
        && ! route.armed() && route.observedOutputEpoch() == 0;
}

#include "AppCompareReblockFixture.h"
}

#include "AppComparePeakLossFixture.h"
#include "H806AppGainTruth.h"

int main()
{
    if (!nativeAppDeadline()) return 91;
    using namespace hypha;
    namespace fixture = tests::app_ref;
    using S = output_owner::State;
    using R = app_compare::RefOutput;
    constexpr R::Callback ordinary {true, false, false, false, false, 0};
    R route;
    std::uint64_t sequence = 1, now = 100;
    if (! fixture::arm (route, now)) return 1;
    std::array<float, fixture::frames> left {}, right {};
    const std::array<float*, 2> pointers {left.data(), right.data()};
    const auto verify = [&](bool expectE, R::Callback facts, bool revoke = false)
    {
        // A new App fades in over 10 ms, and an allowed return to A fades out over 5 ms.
        for (int warm = 0; warm < 8 && ! revoke && (expectE || (route.switching() && R::allowed (facts) && facts.twoMix)); ++warm)
        {
            if (! fixture::push (route, sequence++, ++now)) return false;
            left.fill (-0.0f); right.fill (0.125f);
            route.render (pointers.data(), 2, fixture::frames, 48000, now, facts, [] {});
        }
        if (! fixture::push (route, sequence++, ++now)) return false;
        left.fill (-0.0f); right.fill (0.125f);
        const auto l = left, r = right;
        bool before = false;
        route.noteDAW (pointers.data(), 2, fixture::frames, ! facts.offline && ! facts.bypassed);
        const auto rendered = route.render (pointers.data(), 2, fixture::frames, 48000, now, facts,
            [&] { before = true; if (revoke) route.stop(); });
        if (rendered != expectE || before != (expectE || revoke)) return false;
        if (expectE)
        {
            const float gain = static_cast<float> (std::pow (10.0, -6.0 * 0.05));
            for (int i = 0; i < fixture::frames; ++i)
                if (left[i] != 0.25f * gain || right[i] != -0.5f * gain) return false;
            return true;
        }
        return std::memcmp (l.data(), left.data(), sizeof left) == 0
            && std::memcmp (r.data(), right.data(), sizeof right) == 0;
    };
    // Same positive packet, once deselected and once selected; the positive
    // control prevents an always-A implementation from appearing to pass.
    if (! verify (false, ordinary)) return 2;
    route.select (true);
    if (! verify (true, ordinary) || route.observedOutputEpoch() == 0) return 3;
    route.select (false);
    route.select (true);
    if (route.observedOutputEpoch() != 0 || ! verify (true, ordinary)
        || route.observedOutputEpoch() == 0) return 3;
    route.noteHostBlockWithoutApp();
    if (route.observedOutputEpoch() != 0 || ! route.armed()
        || ! verify (true, ordinary) || route.observedOutputEpoch() != fixture::epoch) return 3;
    // A current process callback may carry E even while transport is stopped.
    constexpr R::Callback stopped {false, false, false, false, false, 0};
    if (! verify (true, stopped) || ! route.dawSignal() || ! route.appSignal()) return 7;
    using namespace app_compare;
    using Event = PostHelperLifecycle::Event;
    PostHelperRefCommands commands;
    const auto accepted = PostAppRequestResult::accepted;
    const auto verified = PostHelperBundleAdmission::verified;
    const PostHelperRefCommands::SourceEvidence source {82, 100, 0, true, true};
    const auto id = fixture::epoch;
    if (commands.request (PostAppAction::choose, id, verified).result != accepted
        || commands.observe (id, Event::helloVerified).result != accepted
        || commands.observeChoice (id, source).result != accepted
        || commands.request (PostAppAction::listenApp, id, verified).result == accepted
        || commands.request (PostAppAction::start, id, verified).result != accepted
        || commands.observeCaptureReady (id, source, PostHelperRefCommands::CaptureAdmission::userPermitted, true).result != accepted
        || commands.observeAudioOutput (route.observedOutputEpoch(), true).result != accepted) return 8;
    for (auto action : { PostAppAction::listenA, PostAppAction::listenApp })
    {
        const auto decision = commands.request (action, id + 1, verified);
        if (decision.result != accepted || decision.effect.actions || ! commands.listening()
            || commands.wantsApp() != (action == PostAppAction::listenApp)) return 9;
        commands.syncSelection (route);
        if (! verify (commands.wantsApp(), stopped) || route.matchPercent() != 100) return 10;
        const auto view = commands.snapshot (true, true, route.observedOutputEpoch());
        if (view.generation != id || view.phase != Snapshot::Phase::listening
            || view.hearingApp != commands.wantsApp() || view.selectedPid != source.pid) return 11;
    }
    auto track = stopped;
    track.twoMix = false;
    if (R::allowed (track) || ! verify (false, track) || ! route.pendingTrackReturn()
        || ! verify (false, stopped)) return 12;
    commands.syncSelection (route);
    if (commands.wantsApp() || route.matchPercent() != 100 || ! verify (false, stopped)
        || commands.request (PostAppAction::listenApp, id, verified).result != accepted) return 13;
    commands.syncSelection (route);
    if (! verify (true, stopped)) return 14;
    for (auto blocked : { R::Callback {false, true, false, false, false, 0},
                          R::Callback {false, false, true, false, false, 0},
                          R::Callback {false, false, false, true, false, 0},
                          R::Callback {true, true, false, false, false, 0},
                          R::Callback {true, false, true, false, false, 0},
                          R::Callback {true, false, false, true, false, 0},
                          R::Callback {true, false, false, false, true, 0},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::record)},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::localBlind)},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::versionBlind)},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::liveSession)},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::audition)} })
        if (! verify (false, blocked)) return 4;
    // (e) A pending match may complete on the worker after listenA. No
    // rendered sample, queued pair or scalar may cross that boundary.
    R rearm;
    rearm.noteDAW (pointers.data(), 2, fixture::frames, true);
    if (! rearm.dawSignal()) return 15; // actual input, even without a choice
    left.fill (0); right.fill (0);
    rearm.noteDAW (pointers.data(), 2, fixture::frames, true);
    if (rearm.dawSignal()) return 16;
    PostHelperRefCommands pending;
    if (! rearm.armQuiescent ({ fixture::identity, 48000, 1, fixture::stereo, 100000000 }, id, true)
        || ! fixture::state (rearm, fixture::wire::State::audioValid, now)
        || pending.request (PostAppAction::choose, id, verified).result != accepted
        || pending.observe (id, Event::helloVerified).result != accepted
        || pending.observeChoice (id, source).result != accepted
        || pending.request (PostAppAction::start, id, verified).result != accepted
        || pending.observeCaptureReady (id, source, PostHelperRefCommands::CaptureAdmission::userPermitted, true).result != accepted)
        return 17;
    rearm.select (true);
    unsigned sent = 1;
    const auto block = [&] (bool pass) {
        for (int warm = 0; warm < 8 && (pass || rearm.switching()); ++warm)
        {
            if (! fixture::push (rearm, sent++, ++now)) return false;
            left.fill (-0.0f); right.fill (0.125f);
            rearm.render (pointers.data(), 2, fixture::frames, 48000, now, ordinary, [] {});
        }
        if (! fixture::push (rearm, sent++, ++now)) return false;
        left.fill (-0.0f); right.fill (0.125f);
        const auto rendered = rearm.render (pointers.data(), 2, fixture::frames, 48000, now, ordinary, [] {});
        return rendered == pass && (pass ? left[0] > 0.f && right[0] < 0.f
                                          : left[0] == 0.f && right[0] == 0.125f);
    };
    if (! block (false) || pending.request (PostAppAction::listenA, id, verified).result != accepted) return 18;
    rearm.chooseApp (false);
    const auto old = planMatch ({ -23, -12, 100, 100, id }, { -17, -6, 100, 100, id }, id);
    rearm.publishMatch (old);
    if (! block (false) || ! rearm.mustRestartMatch() || rearm.matchPercent() != 0
        || pending.snapshot (true, true, 0).selectedPid != source.pid) return 19;
    if (pending.request (PostAppAction::listenApp, id, verified).result != accepted) return 20;
    rearm.chooseApp (true);
    if (! block (false) || ! rearm.discardInterruptedPairs()
        || ! block (false) || rearm.matchPercent() == 100 || rearm.observedOutputEpoch()) return 21;
    rearm.publishMatch (planMatch ({ -20, -12, 100, 100, id }, { -17, -6, 100, 100, id }, id));
    if (! block (true) || rearm.matchPercent() != 100
        || left[0] != 0.25f * static_cast<float> (std::pow (10.0, -3.0 * 0.05))) return 22;
    rearm.chooseApp (false);
    if (! block (false) || rearm.mustRestartMatch() || rearm.matchPercent() != 100) return 23;
    rearm.chooseApp (true);
    if (! block (true)) return 24;
    rearm.chooseApp (false);
    rearm.chooseDifferentApp();
    if (! block (false) || rearm.observedOutputEpoch()) return 25;
    // (f) Retiring a child must not stand in for a witnessed return to A.
    // The old generation is still the one owed proof, even after Change.
    for (auto action : { PostAppAction::stop, PostAppAction::returnToA, PostAppAction::change })
    {
        PostHelperRefCommands returningOwner;
        const auto view = [&] { return returningOwner.snapshot (true, true, 0); };
        if (returningOwner.request (PostAppAction::choose, id, verified).result != accepted
            || view().awaitingAOutput
            || returningOwner.request (action, id, verified).result != accepted
            || ! view().awaitingAOutput) return 26;
        const auto released = returningOwner.observe (id, Event::quiescent);
        if (released.result != accepted || released.verifyForChange != (action == PostAppAction::change)
            || view().phase != Snapshot::Phase::idle || ! view().awaitingAOutput) return 27;
        if (released.verifyForChange
            && (returningOwner.request (PostAppAction::choose, id + 1, verified).result != accepted
                || view().generation != id + 1 || ! view().awaitingAOutput)) return 28;
        returningOwner.observeReturnProof (id + 1, 19, 19, true);
        returningOwner.observeReturnProof (id, 20, 19, true);
        returningOwner.observeReturnProof (id, 21, 19, false);
        returningOwner.observeReturnProof (id, 0, 0, true);
        if (! view().awaitingAOutput || view().aOutputConfirmed) return 29;
        returningOwner.observeReturnProof (id, 20, 22, true);
        if (view().awaitingAOutput || view().aOutputConfirmed) return 30;
        if (released.verifyForChange)
        {
            if (returningOwner.request (PostAppAction::stop, id + 1, verified).result != accepted) return 31;
            returningOwner.observeReturnProof (id, 21, 21, true);
            if (! view().awaitingAOutput) return 32;
        }
    }
    if (! verify (false, ordinary, true)) return 5;
    if (! reblock()) return 6;
    if (! fixture::switching()) return 36;
    if (! fixture::signalAges()) return 38;
    if (! productIngress()) return 7;
    if (! productFraming()) return 8;
    if (! uiEpochReadWhileWorkerRearms()) { std::cerr << "APP UI read crossed a retired epoch\n"; return 35; }
    if (! fixture::replacementMatchCannotUseRetiredFacts()) { std::cerr << "APP rematch epoch and headroom\n"; return 34; }
    if (! fixture::twoSuccessiveReplacementsDoNotReuseTheSameSong()) { std::cerr << "APP same-content replacement or rematch reused retired facts\n"; return 49; }
    if (! fixture::currentInPlaceMatchOffers()) { std::cerr << "APP current-source one-step match\n"; return 59; }
    if (! fixture::rematchWaitKeepsTheStandingMatch()) { std::cerr << "APP rematch waiting for the DAW\n"; return 58; }
    if (! dawRematchCollectsWithoutChangingOutput()) { std::cerr << "DAW playback must stay bit-exact through a fresh APP match\\n"; return 60; }
    if (! fixture::firstWindowsMatchWaitsForSelection()) { std::cerr << "APP first match queued before selection\n"; return 61; }
    if (! lossReasons()) return 37;
    if (! peakLoss()) { std::cerr << "display-only APP true-peak shortfall\n"; return 33; }
    if (! h806AppGainTruth()) { std::cerr << "H806 input gain truth\n"; return 92; }
    std::cout << "REF APP: E positive, bit-identical A fallback, bounded split/merge/underflow/expiry\n";
}
