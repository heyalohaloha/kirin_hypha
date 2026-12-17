#include "AppCompareRefFixture.h"
#include "AppRematchEpochTest.h"
#include "../src/app_compare/PostHelperRefCommands.h"
#include "../src/app_compare/PostHelperProcessorPort.h"
#include "../src/app_compare/PostHelperAudioIngress.h"
#include "../src/app_compare/PostHelperAudioFraming.h"
#include "../src/app_compare/PostHelperAudioFormatAgreement.h"
#include "../src/app_compare/PostHelperAudioLease.h"
#include "../src/app_compare/PostHelperAReturnWitness.h"
#include "../tools/app_compare_mac/TapWireAdapter.h"
#include <iostream>

namespace
{
using Snapshot = hypha::app_compare::PostAppSnapshot;
using hypha::app_compare::presentAuthenticatedPostAppSnapshot;
constexpr Snapshot unwitnessed {Snapshot::Phase::listening, {}, 0, true};
constexpr Snapshot claimed {Snapshot::Phase::listening, {}, 7, true};
static_assert(presentAuthenticatedPostAppSnapshot(unwitnessed, true, 0).phase == Snapshot::Phase::hidden);
static_assert(presentAuthenticatedPostAppSnapshot(claimed, false, 7).phase == Snapshot::Phase::matching);
static_assert(presentAuthenticatedPostAppSnapshot(claimed, true, 6).phase == Snapshot::Phase::matching);
static_assert(presentAuthenticatedPostAppSnapshot(claimed, true, 7).phase == Snapshot::Phase::listening);
static_assert(! presentAuthenticatedPostAppSnapshot(claimed, true, 7).aOutputConfirmed);
constexpr Snapshot returning{Snapshot::Phase::recovering, hypha::app_compare::PostHelperLifecycle::Reason::returned, 7, false};
static_assert(presentAuthenticatedPostAppSnapshot(returning, true, 0, 7).aOutputConfirmed);
static_assert(! presentAuthenticatedPostAppSnapshot(returning, false, 0, 7).aOutputConfirmed);
static_assert(! presentAuthenticatedPostAppSnapshot(returning, true, 0, 6).aOutputConfirmed);
static_assert(! presentAuthenticatedPostAppSnapshot(claimed, true, 7, 7).aOutputConfirmed);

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
        || lease.forwarded(7, start + 750ms))
        return false;
    lease.end(7);
    if (lease.start(7, start + 751ms) || ! lease.start(8, start + 751ms))
        return false;
    lease.end(7);
    return lease.forwarded(8, start + 1500ms) && lease.isLive(8, start + 2200ms);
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
    if (frame.commit(1) != Read::partial || frame.commit(size - 1) != Read::complete
        || frame.size() != size || frame.packet()[0] != 0x7f)
        return false;
    frame.clear();
    if (frame.pending() || frame.packet()[0] != 0)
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
        || route.observedOutputEpoch() != f::epoch || left < 0.125f || right >= 0.0f)
        return false;
    wire::store32(packet.data() + 44, f::identity.formatGeneration + 1);
    return app::forwardAdmittedPostHelperAudio(route, hello, format, consent, packet.data(), packet.size(), now + 2) == Result::rejected
        && ! route.armed() && route.observedOutputEpoch() == 0;
}

bool reblock()
{
    using R = hypha::app_compare::RefOutput;
    namespace f = hypha::tests::app_ref;
    constexpr R::Callback ordinary {true, false, false, false, false, 0};
    R route;
    std::uint64_t now = 100, sequence = 1, first = 0;
    if (! f::arm (route, now)) return false;
    route.select (true);
    const auto put = [&](std::uint32_t n, std::uint32_t value)
    {
        if (! f::pushSized (route, sequence++, first, ++now, n, value)) return false;
        first += n;
        return true;
    };
    std::array<float, f::frames> l {}, r {};
    std::array<float*, 2> channels {l.data(), r.data()};
    const auto take = [&](float firstValue, float lastValue, bool positive)
    {
        l.fill (-0.0f); r.fill (0.125f);
        const auto originalL = l, originalR = r;
        const auto didWrite = route.render (channels.data(), 2, f::frames, 48000, ++now,
                                            ordinary, [] {});
        if (didWrite != positive) return false;
        if (! positive)
            return std::memcmp (l.data(), originalL.data(), sizeof l) == 0
                && std::memcmp (r.data(), originalR.data(), sizeof r) == 0;
        const float gain = static_cast<float> (std::pow (10.0, -6.0 * 0.05));
        for (int i = 0; i < f::frames; ++i)
            if (l[i] != (i < f::frames / 2 ? firstValue : lastValue) * gain || r[i] != -0.5f * gain)
                return false;
        return true;
    };
    if (! put (128, 0x3e800000u) || ! take (0.25f, 0.25f, true)
        || ! take (0.25f, 0.25f, true)) return false; // one packet across two callbacks
    if (! put (32, 0x3e800000u) || ! put (32, 0x3e000000u)
        || ! take (0.25f, 0.125f, true)) return false; // two packets, exact order
    if (! put (32, 0x3f000000u) || ! take (0, 0, false)
        || ! put (64, 0x3e000000u) || ! take (0.125f, 0.125f, true))
        return false; // partial underflow never touches A and never replays the old prefix
    if (! put (128, 0x3e800000u) || ! take (0.25f, 0.25f, true)) return false;
    route.select (false);
    if (! take (0, 0, false)) return false;
    route.select (true);
    if (! take (0, 0, false)) return false; // a tail cannot survive deselection
    if (! put (128, 0x3e800000u) || ! take (0.25f, 0.25f, true)) return false;
    now += 100000001;
    return take (0, 0, false); // the oldest partial packet expired, never emit it
}
}

static bool peakLoss()
{
    using namespace hypha::app_compare;
    namespace wire = kirin::app_compare::wire;
    for (const unsigned rate : {44100u, 48000u, 96000u})
    {
        const auto fail = [rate] (int line) {
            std::cerr << "APP peak case " << rate << " Hz, line " << line << '\n';
            return false;
        };
        // Unequal energy per period; verify power weighting, not average dB.
        AppPeakLoss<4096> meter;
        const auto tick = rate / 100;
        meter.configure (rate);
        for (unsigned t = 0; t < 300; ++t)
        {
            for (unsigned i = 0; i < tick; ++i)
                meter.frame (t < 150 ? 4.0 : 1.0, 1., 1., 1., 1., true);
            meter.endBlock (t < 150 ? .8 : 1.);
            if (t < 299 && meter.powerRatio() != 1.f) return fail (__LINE__);
        }
        if (std::abs (meter.powerRatio() - .712f) > 1e-6f) return fail (__LINE__);
        meter.reset();
        for (unsigned t = 0; t < 301; ++t)
        {
            for (unsigned i = 0; i < tick; ++i)
                meter.frame (t == 298 ? 100000.0 : 1.0, 1., 1., 1., 1., true);
            meter.endBlock (t == 298 ? .1 : 1.);
        }
        if (meter.powerRatio() != 1.f) return fail (__LINE__); // one very loud transient
        meter.reset();
        for (unsigned t = 0; t < 300; ++t)
        {
            for (unsigned i = 0; i < tick; ++i) meter.frame (1.0, .8, .8, .8, 1., true);
            meter.endBlock (1.);
        }
        if (meter.powerRatio() != 1.f) return fail (__LINE__); // pre-existing loudness guard alone
        mac::TapWireAdapter sender;
        constexpr unsigned frames = 1024;
        constexpr std::uint64_t epoch = 91;
        sender.identity = {11, 12, epoch, 1};
        sender.clockDomain = sender.tickNumerator = sender.tickDenominator = 1;
        RefOutput route (true);
        if (! route.armQuiescent ({sender.identity, rate, 1, wire::Layout::stereoLR, 100000000}, epoch))
            return fail (__LINE__);
        route.publishMatch (planMatch ({-5, -3, 100, 100, epoch}, {-5, -3, 100, 100, epoch}, epoch));
        std::array<std::uint8_t, mac::TapWireAdapter::maxPacketBytes> bytes {};
        float interleaved[frames * 2] {}, left[frames] {}, right[frames] {};
        float* out[] {left, right};
        const auto feed = [&] (unsigned block, float volume) {
            for (unsigned i = 0; i < frames; ++i)
            {
                const auto v = volume * static_cast<float> (std::sin ((block * frames + i) * (2.0 * std::acos (-1.) * 1000 / rate)));
                interleaved[2 * i] = interleaved[2 * i + 1] = v;
            }
            const auto time = (static_cast<std::uint64_t> (block) * frames * 1000000000 / rate) + 1000;
            const auto size = sender.encode ({{rate, 2}, interleaved, frames, time, epoch}, bytes.data(), bytes.size());
            if (block == 0)
            {
                if (! route.inputFirstApprovedProductFrame (epoch, bytes.data(), size, time + 1)) return fail (__LINE__);
                route.select (true);
            }
            else if (! route.input (bytes.data(), size, time + 1)) return fail (__LINE__);
            if (! route.render (out, 2, frames, rate, time + 2, {true, false, false, false, false, 0}, [] {}))
                return fail (__LINE__);
            for (unsigned i = 0; i < frames; ++i)
                if (left[i] != right[i] || std::abs (left[i]) > .891251f) return fail (__LINE__);
            return true;
        };
        const unsigned blocks = (rate * 4 + frames - 1) / frames;
        for (unsigned j = 0; j < blocks; ++j)
            if (! feed (j, .99f)) return fail (__LINE__);
        if (route.peakShortfallDb (epoch) < .6f || route.peakShortfallDb (epoch) > 3.f
            || route.peakShortfallDb (epoch + 1) != 0.f || route.matchShortfallDb (epoch) != 0.f)
        {
            std::cerr << "loss " << route.peakShortfallDb (epoch)
                      << ", base gap " << route.matchShortfallDb (epoch)
                      << ", limited " << route.monitorLimited() << '\n';
            return fail (__LINE__);
        }
        std::cout << "peak-only display " << rate << " Hz: " << route.peakShortfallDb (epoch) << " dB\n";
        for (unsigned j = blocks; j < 2 * blocks; ++j)
            if (! feed (j, .10f)) return fail (__LINE__);
        if (route.peakShortfallDb (epoch) != 0.f) return fail (__LINE__);
        for (unsigned j = 2 * blocks; j < 3 * blocks; ++j)
            if (! feed (j, .99f)) return fail (__LINE__);
        if (route.peakShortfallDb (epoch) <= .5f) return fail (__LINE__);
        route.select (false);
        route.select (true);
        if (route.peakShortfallDb (epoch) != 0.f || ! feed (3 * blocks, .99f)
            || route.peakShortfallDb (epoch) != 0.f) return fail (__LINE__);
    }
    return true;
}

int main()
{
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
                          R::Callback {true, false, false, false, false, output_owner::bit (S::recordKeep)},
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
    const auto block = [&] (int tick, bool pass) {
        if (! fixture::push (rearm, static_cast<unsigned> (tick), ++now)) return false;
        left.fill (-0.0f); right.fill (0.125f);
        const auto rendered = rearm.render (pointers.data(), 2, fixture::frames, 48000, now, ordinary, [] {});
        return rendered == pass && (pass ? left[0] > 0.f && right[0] < 0.f
                                          : left[0] == 0.f && right[0] == 0.125f);
    };
    if (! block (1, false) || pending.request (PostAppAction::listenA, id, verified).result != accepted) return 18;
    rearm.chooseApp (false);
    const auto old = planMatch ({ -23, -12, 100, 100, id }, { -17, -6, 100, 100, id }, id);
    rearm.publishMatch (old);
    if (! block (2, false) || ! rearm.mustRestartMatch() || rearm.matchPercent() != 0
        || pending.snapshot (true, true, 0).selectedPid != source.pid) return 19;
    if (pending.request (PostAppAction::listenApp, id, verified).result != accepted) return 20;
    rearm.chooseApp (true);
    if (! block (3, false) || ! rearm.discardInterruptedPairs()
        || ! block (4, false) || rearm.matchPercent() == 100 || rearm.observedOutputEpoch()) return 21;
    rearm.publishMatch (planMatch ({ -20, -12, 100, 100, id }, { -17, -6, 100, 100, id }, id));
    if (! block (5, true) || rearm.matchPercent() != 100
        || left[0] != 0.25f * static_cast<float> (std::pow (10.0, -3.0 * 0.05))) return 22;
    rearm.chooseApp (false);
    if (! block (6, false) || rearm.mustRestartMatch() || rearm.matchPercent() != 100) return 23;
    rearm.chooseApp (true);
    if (! block (7, true)) return 24;
    rearm.chooseApp (false);
    rearm.chooseDifferentApp();
    if (! block (8, false) || rearm.observedOutputEpoch()) return 25;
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
        returningOwner.observeReturnProof (id, 18, 19, true);
        returningOwner.observeReturnProof (id, 19, 19, false);
        returningOwner.observeReturnProof (id, 0, 0, true);
        if (! view().awaitingAOutput || view().aOutputConfirmed) return 29;
        returningOwner.observeReturnProof (id, 20, 20, true);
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
    if (! productIngress()) return 7;
    if (! productFraming()) return 8;
    if (! fixture::replacementMatchCannotUseRetiredFacts()) { std::cerr << "APP rematch epoch and headroom\n"; return 34; }
    if (! peakLoss()) { std::cerr << "display-only APP true-peak shortfall\n"; return 33; }
    std::cout << "REF APP: E positive, bit-identical A fallback, bounded split/merge/underflow/expiry\n";
}
