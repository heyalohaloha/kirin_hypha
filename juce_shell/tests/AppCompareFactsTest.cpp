#include "WinCompletedAppListCases.h"
#include "../src/app_compare/PostHelperProductFacts.h"
#include "../src/app_compare/PostAppPickerKeyboardChoice.h"
#include "../src/app_compare/PostHelperAudioFormatAgreement.h"
#include "../src/app_compare/PostAppWinDirectPolicy.h"
#include "../src/app_compare/PostHelperNativeReady.h"
#include "../src/app_compare/PostHelperRefCommands.h"
#include "../src/app_compare/PostAppOutputWitness.h"
#include "../src/app_compare/PostHelperFirstCommandWait.h"
#include "../src/app_compare/PostAppReplacementOffer.h"
#include "../src/app_compare/DirectAppVolumeDisplay.h"
#include "../src/HyphaReferenceAppEndHeader.h"
#include <future>

using hypha::app_compare::nativeFormat;

static_assert(nativeFormat(44100.0).rateHz == 44100);
static_assert(nativeFormat(48000.0).rateHz == 48000);
static_assert(nativeFormat(48000.0).clockDomain == 1);
static_assert(nativeFormat(48000.0).formatGeneration == 480);
static_assert(nativeFormat(96000.0).rateHz == 96000);
static_assert(nativeFormat(88200.0).rateHz == 0);
static_assert(nativeFormat(88200.0).clockDomain == 0);
static_assert(nativeFormat(88200.0).formatGeneration == 0);
static_assert(nativeFormat(47999.9).rateHz == 0);
static_assert(nativeFormat(176400.0).rateHz == 0 && nativeFormat(192000.0).rateHz == 0);
static_assert(nativeFormat(0.0).formatGeneration == 0);

int main()
{
    {
        using namespace hypha::app_compare;
        using namespace std::chrono_literals;
        PostAppLocalDawWitness local;
        local.begin(8);
        const auto first = local.request();
        local.publish(first, 8, true);
        local.publish(first, 9, false);
        if (!local.pending(9, true)) return 91;
        local.publish(first, 10, true);
        local.publish(first, 11, false);
        if (local.pending(12, false)) return 92;
        local.begin(12);
        local.publish(first, 13, true);
        if (!local.pending(13, true)) return 93;
        local.cancel();
        if (local.pending(14, true)) return 94;
        local.begin(14);
        local.publish(local.request(), 15, true, 6, 14);
        if (local.pending(15, true, 6, 14) || !local.pending(15, true, 7, 14)
            || !local.pending(15, true, 6, 15)) return 111;
        local.publish(local.request(), 16, true, 7, 15);
        if (local.pending(16, true, 7, 15)) return 112;
        PostAppNativeAuditionWitness native;
        std::atomic<std::uint64_t> host {17};
        {
            PostAppNativeAuditionWitness::Block callback(&native, host);
            native.stage(55, 7);
            if (native.current(17, true, 55, 7, 16)) return 113;
        }
        if (!native.current(17, true, 55, 7, 16) || native.current(17, true, 55, 8, 16)
            || native.current(17, true, 55, 7, 17) || native.current(18, true, 55, 7, 16)) return 114;
        PostAppIdleWait idle;
        const PostAppIdleWait::Clock::time_point start {};
        if (idle.expired(1, 5, false, start) || idle.expired(1, 5, false, start + 1999ms)
            || idle.expired(1, 6, false, start + 2s) || idle.expired(2, 6, false, start + 4s)
            || idle.expired(2, 6, true, start + 6s) || !idle.expired(2, 6, false, start + 8s)) return 95;
        PostHelperRefCommands owner;
        owner.request(PostAppAction::choose, 1, PostHelperBundleAdmission::verified);
        owner.request(PostAppAction::stop, 1, PostHelperBundleAdmission::verified);
        owner.observe(1, PostHelperLifecycle::Event::quiescent);
        owner.observeReturnProof(0, 0, 5, true, 1);
        owner.observeReturnProof(0, 0, 5, false, 2);
        if (appSideOffer(owner.snapshot(true, false, 0))) return 96;
        owner.observeReturnProof(0, 0, 5, false, 1);
        const auto view = owner.snapshot(true, false, 0);
        if (view.aOutputConfirmed || appSideOffer(view) != PostAppAction::choose) return 97;
    }
    {
        using namespace hypha::app_compare;
        using Reason = PostHelperLifecycle::Reason;
        using Action = PostAppAction;
        using Event = PostHelperLifecycle::Event;
        const auto verified = PostHelperBundleAdmission::verified;
        PostHelperRefCommands owner;
        owner.request(Action::choose, 1, verified);
        owner.request(Action::change, 1, verified);
        if (!owner.observe(1, Event::quiescent).verifyForChange) return 98;
        owner.request(Action::choose, 2, verified);
        owner.observe(2, Event::helloVerified);
        owner.observeChoice(2, {91, 5, 0, false, true});
        if (owner.snapshot(true, true, 0).pendingReturnEpoch != 1) return 99;
        owner.observeChoice(2, {91, 5, 0, true, true});
        auto view = owner.snapshot(true, true, 0);
        if (showsAppReturnPending(view) || view.selectedPid != 91 || view.aOutputConfirmed
            || appSideOffer(view) != Action::start) return 100;
        owner.request(Action::stop, 2, verified);
        owner.observeReturnProof(1, 11, 12, true);
        if (owner.snapshot(true, true, 0).pendingReturnEpoch != 2) return 101;
        using Offer = PostAppReplacementOffer;
        const Offer offer {2, 91};
        if (offer.row(0, 2) || offer.row(3, 2) || offer.row(2, 2) != 1 || offer.matches({3, 91})
            || Offer::failure(WinListState::failed) != Reason::appListFailed
            || Offer::failure(WinListState::empty) != Reason::noEligibleAppListed
            || Offer::failure(WinListState::ready, true) != Reason::closed
            || replacementFailureKey(Offer::failure(WinListState::ready))) return 102;
        for (auto failure : {Reason::closed, Reason::appListFailed, Reason::noEligibleAppListed, Reason::startFailure})
        {
            view.replacementFailure = failure;
            if (!replacementFailureKey(failure) || appSideOffer(view) != Action::start) return 103;
        }
        view.phase = PostAppSnapshot::Phase::idle;
        view.reason = Reason::stopped;
        view.hostLive = true;
        if (hypha::reference_ui::appEndReturnedToDaw(view)) return 104;
        view.aOutputConfirmed = true;
        if (!hypha::reference_ui::appEndReturnedToDaw(view)) return 105;
    }
    {
        using namespace hypha::app_compare;
        std::atomic<std::uint64_t> changes {};
        win_direct::SliderObservation one, two;
        const auto stale = one.beforeRead();
        one.observe(.3f, changes);
        one.readback(stale, .2f, changes); // concurrent event supersedes the old poll
        one.readback(one.beforeRead(), .3f, changes);
        two.readback(two.beforeRead(), .7f, changes);
        two.observe(.7f, changes); // late notification for the same move
        if (changes != 2) return 106;
        DirectLevelHistory history;
        PostAppSnapshot view;
        view.generation = 7; view.selectedPid = 44; view.hostLive = true;
        view.initialAppGainKnown = true; view.matchPercent = 100;
        view.directVolume = PostAppSnapshot::DirectVolume::handedOff;
        view.phase = PostAppSnapshot::Phase::listening;
        const auto updated = [&](std::uint64_t revision) {
            view.userVolumeChanges = changes.load();
            history.present(view, revision, matchWindowTicks);
            return directAppVolumeDisplay(view, true, true).updated;
        };
        if (updated(4)) return 107;
        {
            auto loud = view;
            loud.directVolume = PostAppSnapshot::DirectVolume::unlowered;
            for (const bool heard : { false, true })
            {
                const auto shown = directAppVolumeDisplay(loud, true, heard);
                if (! shown.heading || std::strcmp(shown.heading, "App sound is also playing directly")
                    || ! shown.level || std::strcmp(shown.level, "Press APP to choose again.") || shown.updated) return 180;
            }
            if (directAppVolumeDisplay(loud, false, true).level) return 181;
        }
        {
            // An app that quit while lowered starts again as another process.
            const std::string app = "{0.0.0}.{a}|\\Device\\V\\p%b.exe%b{0}|1";
            if (! win_direct::sameApplication(app + "%b4120", 4120, app + "%b77", 77)
                || ! win_direct::sameApplication(app + "%b4120", 4120, app + "%b4120", 4120)) return 182;
            if (win_direct::sameApplication(app + "%b4120", 4120, app + "%b77", 4120) // not the stated process
                || win_direct::sameApplication(app + "%b120", 20, app + "%b77", 77)
                || win_direct::sameApplication(app + "x%b4120", 4120, app + "%b77", 77)
                || win_direct::sameApplication(app, 1, app, 1)
                || win_direct::sameApplication("%b77", 77, "%b77", 77)) return 183;
            // Media Player's session names no process: alike before and after a restart.
            if (! win_direct::sameApplication(app + "%b#", 4120, app + "%b#", 77)
                || win_direct::sameApplication(app + "%b#", 4120, app + "x%b#", 77)
                || win_direct::sameApplication("%b#", 4120, "%b#", 77)
                || win_direct::sameApplication(app + "%b#1", 4120, app + "%b#1", 77)) return 187;
            using win_direct::Reopened;
            const win_direct::Process was { 4120, 100 }, again { 77, 200 }, sibling { 78, 50 };
            if (win_direct::reopened(was, again, win_direct::reduced) != Reopened::restore
                || win_direct::reopened(was, was, win_direct::reduced) != Reopened::restore
                || win_direct::reopened(was, sibling, win_direct::reduced) != Reopened::restore) return 184;
            for (const float level : { 0.f, .00011f, .3f, 1.f })
                if (win_direct::reopened(was, again, level) != Reopened::settled
                    || win_direct::reopened(was, sibling, level) != Reopened::wait
                    || win_direct::reopened(was, was, level) != Reopened::wait) return 185;
            if (win_direct::reopened(was, {}, win_direct::reduced) != Reopened::wait
                || win_direct::reopened(was, again, 1.1f) != Reopened::wait) return 186;
        }
        history.accepted(view, 4);
        if (updated(4) || updated(5) || !updated(6)) return 108;
        const auto first = *view.directLevelWindow;
        if (!updated(6) || first.windowCompleted != view.directLevelWindow->windowCompleted) return 109;
        one.observe(.1f, changes); // still no common scalar
        if (updated(6)) return 110;
        history.accepted(view, 6);
        if (!updated(8) || view.directLevelWindow->latestVolumeChange <= first.windowCompleted) return 111;
        history.accepted(view, 8);
        two.observe(0.f, changes);
        two.observe(.7f, changes);
        if (changes != 5 || updated(10)) return 112;
        history.accepted(view, 10);
        view.generation++;
        if (updated(12)) return 113;
        // Only a readback saw .4f. The next notification repeats the last
        // notified value but is still a new movement after that readback.
        one.readback(one.beforeRead(), .4f, changes);
        one.observe(.1f, changes);
        one.observe(.1f, changes);
        one.observe(-1.f, changes);
        if (changes != 7) return 114;
        if (updated(12)) return 115;
        history.accepted(view, 12);
        if (updated(16)) return 116; // a skipped publication is ambiguous
        history.accepted(view, 17);
        if (updated(19)) return 117; // never accept a torn plan
        // The poll saw .4, but both notifications arrived before it could
        // commit. Returning to .1 must not make the stale poll valid again.
        const auto beforeRoundTrip = one.beforeRead();
        one.observe(.4f, changes);
        one.observe(.1f, changes);
        one.readback(beforeRoundTrip, .4f, changes);
        if (changes != 9) return 118;
        one.readback(one.beforeRead(), .1f, changes);
        one.observe(-0.f, changes);
        one.readback(one.beforeRead(), 0.f, changes);
        if (changes != 10) return 119;
        // A notification from the other session cannot invalidate this
        // session's readback, even if the two levels never agree.
        const auto beforeOtherMove = one.beforeRead();
        two.observe(.6f, changes);
        one.readback(beforeOtherMove, .2f, changes);
        if (changes != 12) return 120;
        one.observe(.2f, changes);
        two.readback(two.beforeRead(), .6f, changes);
        if (changes != 12) return 121;
    }
    if (! winCompletedListCases()) return 1;
    using namespace hypha::app_compare;
    {
        AppPickerKeyboardChoice menu;
        if (menu.highlight() != 0) return 85;
        menu.offer (0, true);
        menu.offer (1, false);
        if (menu.highlight() != 1) return 86;
        menu.offer (2, true);
        menu.offer (3, true);
        if (menu.highlight() != 2) return 87; // navigation only: no action or APC signal
    }
    {
        using namespace std::chrono_literals;
        PostHelperFirstCommandWait wait;
        // A pre-wait request is latched, not lost between publish and park.
        wait.accepted();
        if (! wait.wait()) return 70;
        auto waiting = std::async(std::launch::async, [&] { return wait.wait(); });
        if (waiting.wait_for(12ms) != std::future_status::timeout)
        { wait.close(); return 71; }
        wait.accepted();
        if (waiting.wait_for(500ms) != std::future_status::ready)
        { wait.close(); return 72; }
        if (! waiting.get()) return 73;
        auto stopping = std::async(std::launch::async, [&] { return wait.wait(); });
        wait.close();
        if (stopping.get() || wait.wait()) return 74;
    }
    {
        using namespace win_direct;
        constexpr Process original { 47, 800 };
        if (! eligible (true, true, true, false, .35f)
            || eligible (false, true, true, false, .35f)
            || eligible (true, false, true, false, .35f)
            || eligible (true, true, true, true, .35f)
            || eligible (true, true, true, false, reduced)) return 7;
        if (decision (original, original, true, true, false, reduced, .35f) != Recovery::restore) return 8;
        if (decision (original, original, true, true, false, .6f, .35f) != Recovery::discard
            || decision (original, original, true, true, true, reduced, .35f) != Recovery::discard) return 9;
        if (decision (original, original, false, true, false, reduced, .35f) != Recovery::retain
            || decision (original, original, true, false, false, reduced, .35f) != Recovery::retain
            || decision (original, { 47, 801 }, true, true, false, reduced, .35f) != Recovery::retain) return 10;
        const auto gain = inverse (reduced, false, 100, 100);
        if (gain != 10000.f || inverse (reduced, false, 100, 99) != 1.f
            || inverse (0.f, false, 100, 101) != 1.f || inverse (reduced, true, 100, 101) != 1.f
            || inverse (.5f, false, 120, 121) != 2.f) return 11;
        if (! observedCompensation (.5f, 120, 130, 120, 2.f)
            || ! observedCompensation (.5f, 120, 130, 130, 2.f)
            || ! observedCompensation (1.f, 120, 130, 121, 1.f)
            || observedCompensation (.5f, 120, 130, 119, 2.f)
            || observedCompensation (.5f, 120, 130, 121, 1.f)
            || observedCompensation (.5f, 120, 130, 131, 2.f)
            || observedCompensation (1.f, 0, 130, 0, 1.f)
            || observedCompensation (0.f, 120, 130, 121, 1.f)) return 14;
        float in[] { reduced * .5f, -reduced * .25f }, out[2] {};
        const auto copy = [&] { return correct (reinterpret_cast<unsigned char*> (out),
                                                 reinterpret_cast<const unsigned char*> (in), 1, gain); };
        if (! copy() || std::abs (out[0] - .5f) > .00001f || std::abs (out[1] + .25f) > .00001f) return 12;
        in[0] = .9f;
        if (copy()) return 13; // a queued buffer predating the adjustment
        // Media Player's session: S_OK is not the only answer that names an owner.
        if (! namesOwner (0) || ! namesOwner (0x0889000DL) || namesOwner (1)
            || namesOwner (static_cast<std::int32_t> (0x88890004u))) return 90;
        const auto heard = [] (float left, float right)
        {
            const float quiet[2] {}, loud[2] { left, right };
            unsigned char two[sizeof quiet * 2];
            std::memcpy (two, quiet, sizeof quiet);
            std::memcpy (two + sizeof quiet, loud, sizeof loud);
            return DirectLeak::sounds (two, 2);
        };
        // What a lowered session can return at most is not a leak.
        if (heard (0.f, 0.f) || heard (reduced, -reduced) || ! heard (0.f, -.01f) || ! heard (.01f, 0.f)
            || DirectLeak::sounds (nullptr, 1)) return 91;
        DirectLeak leak;
        for (std::uint64_t t = 1000; t < 2500; t += 10)
        {
            leak.observe (t, true, false);
            if (leak.playing (t)) return 92; // lowering a new session takes a moment
        }
        leak.observe (2500, true, false);
        if (! leak.playing (2500) || leak.playing (3100)) return 93; // and it ends with the sound
        leak.observe (3200, true, false);
        if (leak.playing (3200)) return 94; // a new sound counts from its own start
        for (std::uint64_t t = 3210; t <= 4800; t += 10) leak.observe (t, true, false);
        leak.observe (4810, true, true);
        if (leak.playing (4810)) return 95; // confirmed as lowered
    }
    const PostHelperHello offer {PostHelperHelloKind::offer, 1, 2, 3};
    {
        using Layout = kirin::app_compare::wire::Layout;
        const PostHelperAudioFormatOffer admitted {1, {2, 3, 1, 50}, 48000, 1, Layout::stereoLR};
        auto changed = admitted;
        changed.identity.formatGeneration = 51;
        if (! confirmedMacOutputDeviceChange(offer, admitted, changed, 200000000)
            || confirmedMacOutputDeviceChange(offer, admitted, admitted, 200000000)) return 35;
        changed.rateHz = 44100;
        if (confirmedMacOutputDeviceChange(offer, admitted, changed, 200000000)) return 36;
        changed.rateHz = 48000;
        changed.controlEpoch = 2;
        if (confirmedMacOutputDeviceChange(offer, admitted, changed, 200000000)) return 37;
        changed = admitted; changed.identity.formatGeneration = 0;
        if (confirmedMacOutputDeviceChange(offer, admitted, changed, 200000000)) return 38;
    }
    NativeReceipt bytes {};
    PostHelperNativeReady ready {};
    for (auto reason : {NativeRefusal::permission, NativeRefusal::startFailure, NativeRefusal::captureUnavailable})
    {
        if (! writeNativeRefusal(bytes, offer, reason) || readNativeRefusal(bytes, offer) != reason
            || readPostHelperNativeReady(bytes.data(), bytes.size(), offer, ready)) return 1;
        for (auto index : {0, 4, 8, 16, 24, 33, 47})
        {
            auto bad = bytes;
            bad[static_cast<std::size_t>(index)] ^= 1;
            if (readNativeRefusal(bad, offer) != NativeRefusal::invalid) return 2;
        }
    }
    if (! writePostHelperNativeReady(bytes.data(), bytes.size(), offer, {48000, 2, 1, 2})
        || readNativeRefusal(bytes, offer) != NativeRefusal::invalid) return 3;
    using C = PostHelperLifecycle;
    using Ending = PostHelperRefCommands::CaptureEnding;
    for (auto end : {Ending::permissionDenied, Ending::protectedAudio, Ending::sourceExited, Ending::stoppedOrUnknown})
    {
        PostHelperRefCommands commands;
        const PostHelperRefCommands::SourceEvidence proof {12, 1, 0, true, true};
        commands.request(PostAppAction::choose, 1, PostHelperBundleAdmission::verified);
        commands.observe(1, C::Event::helloVerified);
        commands.observeChoice(1, proof);
        commands.request(PostAppAction::start, 0, PostHelperBundleAdmission::verified);
        if (commands.observeCaptureEnded(2, proof, end).result == PostAppRequestResult::accepted) return 4;
        if (commands.observeCaptureEnded(1, proof, end).effect.actions != (C::restoreA | C::retire)) return 5;
        commands.observe(1, C::Event::quiescent);
        const auto shown = commands.snapshot(true, true, 0);
        const auto expected = end == Ending::permissionDenied ? C::Reason::permission
            : end == Ending::protectedAudio ? C::Reason::protectedAudio
            : end == Ending::sourceExited ? C::Reason::closed : C::Reason::captureUnavailable;
        if (shown.reason != expected || shown.phase != PostAppSnapshot::Phase::unavailable
            || shown.directVolume != PostAppSnapshot::DirectVolume::none) return 6;
    }
    {
        PostHelperRefCommands c;
        c.request(PostAppAction::choose, 1, PostHelperBundleAdmission::verified);
        if (c.observe(2, C::Event::noEligibleAppListed).result == PostAppRequestResult::accepted) return 31;
        const auto empty = c.observe(1, C::Event::noEligibleAppListed);
        if (empty.effect.actions != (C::restoreA | C::retire) || empty.effect.reason != C::Reason::noEligibleAppListed)
            return 32;
        c.observe(1, C::Event::quiescent);
        auto shown = c.snapshot(true, true, 0);
        if (shown.phase != PostAppSnapshot::Phase::unavailable || shown.hearingApp || shown.selectedPid > 1) return 33;
        if (c.request(PostAppAction::choose, 2, PostHelperBundleAdmission::verified).result != PostAppRequestResult::accepted)
            return 34;
    }
    for (auto event : {C::Event::unsupportedHostRate, C::Event::hostRateChanged, C::Event::outputDeviceChanged})
    {
        PostHelperRefCommands commands;
        const PostHelperRefCommands::SourceEvidence proof {12, 1, 0, true, true};
        commands.request(PostAppAction::choose, 1, PostHelperBundleAdmission::verified);
        commands.observe(1, C::Event::helloVerified);
        commands.observeChoice(1, proof);
        if (event != C::Event::unsupportedHostRate)
        {
            using Permit = PostHelperRefCommands::CaptureAdmission;
            if (commands.request(PostAppAction::start, 0, PostHelperBundleAdmission::verified).effect.phase
                != C::Phase::preparing) return 21;
            if (commands.observeCaptureReady(1, proof, Permit::userPermitted, true).effect.phase
                != C::Phase::armed) return 22;
            if (commands.observeAudioOutput(1, true).effect.phase != C::Phase::listening
                || ! commands.snapshot(true, true, 1).hearingApp) return 23;
        }
        if (commands.observe(2, event).result == PostAppRequestResult::accepted) return 15;
        if (commands.observe(1, event).effect.actions != (C::restoreA | C::retire)) return 16;
        if (commands.observe(1, C::Event::quiescent).verifyForChange) return 17;
        const auto state = commands.snapshot(true, true, 0);
        const auto expected = event == C::Event::unsupportedHostRate
            ? C::Reason::unsupportedHostRate : event == C::Event::hostRateChanged
                ? C::Reason::hostRateChanged : C::Reason::outputDeviceChanged;
        if (state.reason != expected || state.phase != PostAppSnapshot::Phase::unavailable
            || state.hearingApp || state.selectedPid > 1) return 18;
        if (event != C::Event::unsupportedHostRate)
        {
            if (! state.awaitingAOutput || state.pendingReturnEpoch != 1) return 24;
            commands.observeReturnProof(2, 42, 42, true);
            commands.observeReturnProof(1, 43, 42, true);
            if (! commands.snapshot(true, true, 0).awaitingAOutput) return 25;
            commands.observeReturnProof(1, 42, 42, true);
            const auto returned = commands.snapshot(true, true, 0);
            if (returned.awaitingAOutput || returned.pendingReturnEpoch != 0) return 26;
        }
        if (commands.request(PostAppAction::choose, 2, PostHelperBundleAdmission::verified).result
            != PostAppRequestResult::accepted) return 19;
        if (commands.observe(1, event).result == PostAppRequestResult::accepted) return 20;
    }
    {
        PostHelperRefCommands c;
        const PostHelperRefCommands::SourceEvidence source {12, 1, 0, true, true};
        using Permit = PostHelperRefCommands::CaptureAdmission;
        c.request(PostAppAction::choose, 1, PostHelperBundleAdmission::verified);
        c.observe(1, C::Event::helloVerified);
        c.observeChoice(1, source);
        c.request(PostAppAction::start, 0, PostHelperBundleAdmission::verified);
        if (c.observeCaptureReady(1, source, Permit::userPermitted, true).effect.phase != C::Phase::armed) return 51;
        if (c.observeAudioOutput(1, true).effect.phase != C::Phase::listening) return 52;
        if (c.observe(2, C::Event::windowsOutputInvalidated).result == PostAppRequestResult::accepted) return 53;
        if (c.observe(1, C::Event::windowsOutputInvalidated).effect.actions != (C::restoreA | C::retire)) return 54;
        if (c.observe(1, C::Event::quiescent).verifyForChange) return 55;
        const auto before = c.snapshot(true, true, 0);
        if (! before.awaitingAOutput || before.hearingApp || before.reason != C::Reason::windowsOutputInvalidated) return 56;
        c.observeReturnProof(2, 42, 42, true);
        c.observeReturnProof(1, 43, 42, true);
        if (! c.snapshot(true, true, 0).awaitingAOutput) return 57;
        const auto pending = before.pendingReturnEpoch;
        if (! shouldBindAppReturnRequest(pending, 0)
            || shouldBindAppReturnRequest(pending, pending)
            || shouldBindAppReturnRequest(0, pending)
            || shouldBindAppReturnRequest(pending, pending + 1)) return 60;
        PostAppReturnReceipt audio;
        audio.confirm(pending, 42, 0); // Completed before the message-side binding.
        const auto old = audio.read(42, true, pending, 42);
        if (old.aEpoch != 0 || old.aCallback != 0) return 61;
        audio.confirm(0, 43, 42); // First later block was not ordinary unity POST A.
        const auto wrongRoute = audio.read(43, true, pending, 42);
        if (wrongRoute.aEpoch != 0 || wrongRoute.aCallback != 0) return 62;
        audio.confirm(pending, 44, 42);
        audio.confirm(pending, 45, 42);
        if (audio.read(43, true, pending, 42).aEpoch || audio.read(45, true, pending + 1, 42).aEpoch) return 90;
        const auto actual = audio.read(46, false, pending, 42);
        c.observeReturnProof(actual.aEpoch, actual.aCallback, actual.hostCallback, actual.hostLive);
        if (actual.aEpoch != pending || actual.aCallback != 44 || c.snapshot(true, true, 0).awaitingAOutput) return 58;
        if (c.request(PostAppAction::choose, 2, PostHelperBundleAdmission::verified).result != PostAppRequestResult::accepted) return 59;
    }
    return 0;
}
