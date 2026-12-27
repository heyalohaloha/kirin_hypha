#pragma once

#include "PostHelperProductBundle.h"
#include "PostHelperRefControl.h"

namespace hypha::app_compare
{
// Pure control-thread binding between REF intent and the product transport.
// The processor owns the actual actions. This class neither opens a socket
// nor starts an app, and keeps a pending change scoped to this same lifetime.
class PostHelperRefCommands final
{
public:
    using Control = PostHelperLifecycle;
    using Event = Control::Event;
    using Phase = Control::Phase;
    using Request = PostAppRequestResult;

    struct Decision
    {
        Request result;
        Control::Outcome effect;
        // After retirement, the owner may verify a fresh bundle and allocate
        // a new lifetime only if a still-current explicit Change requested it.
        bool verifyForChange;
    };

    // Verified after the helper has authenticated and the user used its own
    // picker. No target selected by a DAW, command line, label, or guess.
    struct SourceEvidence
    {
        int pid = -1;
        std::uint64_t birthSeconds = 0;
        std::uint32_t birthMicros = 0;
        bool explicitPickerSelection = false;
        bool verifiedSameUser = false;
    };

    // Only the worker can supply the verified current packet/OS result.
    // Unknown and protected audio never become comparable.
    enum class CaptureAdmission { unknown, userPermitted, permissionDenied, protectedAudio };

    Decision request(PostAppAction action, std::uint64_t nextEpoch,
                     PostHelperBundleAdmission bundle) noexcept
    {
        switch (action)
        {
            case PostAppAction::choose:
                if (outcome.phase != Phase::idle)
                    return ignored(Request::busy);
                if (bundle != PostHelperBundleAdmission::verified)
                    return ignored(Request::unavailable);
                changePending = false;
                return begin(nextEpoch);
            case PostAppAction::listenA:
            case PostAppAction::listenApp:
                if (outcome.phase != Phase::listening && outcome.phase != Phase::armed
                    && outcome.phase != Phase::preparing
                    && ! (action == PostAppAction::listenA && (outcome.phase == Phase::ready
                           || outcome.phase == Phase::starting || outcome.phase == Phase::choosing)))
                    return ignored(Request::busy);
                appRequested = action == PostAppAction::listenApp;
                return ignored(Request::accepted); // selection only; no retirement or new match
            case PostAppAction::start:
                if (outcome.phase != Phase::ready)
                    return ignored(Request::busy);
                return apply(currentEpoch, Event::startChosen);
            case PostAppAction::change:
                if (outcome.phase == Phase::idle || outcome.phase == Phase::retiring)
                    return ignored(Request::busy);
                awaitingAEpoch = currentEpoch;
                changePending = true;
                return apply(currentEpoch, Event::returnRequested);
            case PostAppAction::returnToA:
            case PostAppAction::stop:
                changePending = false;
                if (outcome.phase == Phase::idle || outcome.phase == Phase::retiring)
                    return ignored(Request::busy);
                awaitingAEpoch = currentEpoch;
                return apply(currentEpoch, action == PostAppAction::returnToA
                    ? Event::returnRequested : Event::stop);
        }
        return ignored(Request::unavailable);
    }

    // Another app can be chosen beside these without ending them first.
    bool keepsComparisonDuringChoice() const noexcept
    { return outcome.phase == Phase::preparing || outcome.phase == Phase::armed || outcome.phase == Phase::listening; }
    bool idle() const noexcept { return outcome.phase == Phase::idle; }

    // An app was picked in that second chooser: only now does the kept comparison end.
    Decision replaceSource() noexcept
    {
        if (! keepsComparisonDuringChoice())
            return ignored(Request::busy);
        changePending = false;
        awaitingAEpoch = currentEpoch;
        return apply(currentEpoch, Event::returnRequested);
    }

    Decision observeChoice(std::uint64_t epoch, SourceEvidence evidence) noexcept
    {
        if (! isCurrent(epoch) || outcome.phase != Phase::choosing || evidence.pid <= 1
            || evidence.birthSeconds == 0 || evidence.birthMicros >= 1000000
            || ! evidence.explicitPickerSelection || ! evidence.verifiedSameUser)
            return ignored(Request::unavailable);
        choice = evidence;
        // Only an authenticated, explicit new choice supersedes the old return.
        if (awaitingAEpoch < epoch) awaitingAEpoch = 0;
        return apply(epoch, Event::sourceChosen);
    }

    Decision observeChoiceCancelled(std::uint64_t epoch) noexcept
    {
        if (! isCurrent(epoch) || outcome.phase != Phase::choosing)
            return ignored(Request::unavailable);
        changePending = false;
        return apply(epoch, Event::stop);
    }

    Decision observeCaptureReady(std::uint64_t epoch, SourceEvidence proof,
                                 CaptureAdmission permission, bool verifiedCurrentPacket) noexcept
    {
        if (! isCurrent(epoch) || outcome.phase != Phase::preparing || ! sameSelectedSource(proof))
            return ignored(Request::unavailable);
        if (permission == CaptureAdmission::permissionDenied)
            return observe(epoch, Event::permissionDenied);
        if (permission == CaptureAdmission::protectedAudio)
            return observe(epoch, Event::protectedSource);
        if (permission != CaptureAdmission::userPermitted || ! verifiedCurrentPacket)
            return ignored(Request::unavailable);
        return apply(epoch, Event::audioReady);
    }

    // A terminal notification from the OS capture object tied to this source
    // and generation. Losing capture closes E; a generic failure does not
    // establish a permission denial, protected media or an app exit.
    enum class CaptureEnding { permissionDenied, protectedAudio, sourceExited, stoppedOrUnknown };
    Decision observeCaptureEnded(std::uint64_t epoch, SourceEvidence proof,
                                 CaptureEnding ending) noexcept
    {
        if (! isCurrent(epoch) || ! sameSelectedSource(proof)
            || (outcome.phase != Phase::preparing && outcome.phase != Phase::armed
                && outcome.phase != Phase::listening))
            return ignored(Request::unavailable);
        changePending = false;
        switch (ending)
        {
            case CaptureEnding::permissionDenied: return apply(epoch, Event::permissionDenied);
            case CaptureEnding::protectedAudio: return apply(epoch, Event::protectedSource);
            case CaptureEnding::sourceExited: return apply(epoch, Event::sourceClosed);
            case CaptureEnding::stoppedOrUnknown: return apply(epoch, Event::captureUnavailable);
        }
        return ignored(Request::unavailable);
    }

    Decision observeAudioOutput(std::uint64_t callbackOutputEpoch, bool hostHeartbeatLive) noexcept
    {
        if (! isCurrent(callbackOutputEpoch) || ! hostHeartbeatLive || outcome.phase != Phase::armed)
            return ignored(Request::unavailable);
        return apply(callbackOutputEpoch, Event::outputObserved);
    }

    Decision observe(std::uint64_t epoch, Event event) noexcept
    {
        if (! isCurrent(epoch) || event == Event::startVerified || event == Event::sourceChosen
            || event == Event::startChosen || event == Event::returnRequested || event == Event::stop
            || event == Event::audioReady || event == Event::outputObserved
            || event == Event::captureUnavailable)
            return ignored(Request::unavailable);
        switch (event)
        {
            case Event::permissionDenied:
            case Event::sourceClosed:
            case Event::helperClosed:
            case Event::protectedSource:
            case Event::windowsOutputInvalidated:
            case Event::volumeRecordsFull:
            case Event::volumeLevelsDiffer:
            case Event::launchFailed:
            case Event::helperOutdated:
            case Event::unsupportedHostRate:
            case Event::hostRateChanged:
            case Event::outputDeviceChanged:
                if (outcome.phase == Phase::armed || outcome.phase == Phase::listening)
                    awaitingAEpoch = currentEpoch; // A label is not an authenticated A output callback.
                changePending = false;
                break;
            case Event::matchLimited:
            case Event::noSignal:
            case Event::appListFailed:
            case Event::noEligibleAppListed:
            case Event::timedOut:
            case Event::ownerLost: changePending = false; break;
            default: break;
        }
        return apply(epoch, event);
    }

    bool preparingCurrentSource(std::uint64_t epoch) const noexcept
    {
        return isCurrent(epoch) && outcome.phase == Phase::preparing && choice.pid > 1;
    }

    bool armedCurrentSource(std::uint64_t epoch) const noexcept
    {
        return isCurrent(epoch) && choice.pid > 1
            && (outcome.phase == Phase::armed || outcome.phase == Phase::listening);
    }

    template <typename Route>
    void syncSelection(Route& route) noexcept
    {
        if (! listening()) return;
        route.confirmListening();
        if (route.pendingTrackReturn())
        {
            appRequested = false;
            route.select(false);
            route.acknowledgeTrackReturn();
        }
        else route.select(appRequested);
    }
    bool wantsApp() const noexcept { return appRequested; }
    bool listening() const noexcept { return outcome.phase == Phase::listening; }

    // Only consume the processor's authenticated output stamp. This belongs
    // to the retired choice, not the child (if any) active at delivery time.
    void observeReturnProof(std::uint64_t aEpoch, std::uint64_t aCallback,
                            std::uint64_t hostCallback, bool hostLive, std::uint64_t idleDismissal = 0) noexcept
    {
        if (!hostLive && idleDismissal && idleDismissal == awaitingAEpoch)
            awaitingAEpoch = 0; // inactive and fenced, no assertion of actual output
        if (aEpoch != 0 && aEpoch == awaitingAEpoch
            && aCallback != 0 && aCallback <= hostCallback)
            awaitingAEpoch = 0;
    }

    PostAppSnapshot snapshot(bool ownerAvailable, bool hostHeartbeatLive,
                             std::uint64_t callbackOutputEpoch) const noexcept
    {
        if (! ownerAvailable)
            return {};
        auto audiblePhase = outcome.phase;
        if (appRequested && audiblePhase == Phase::listening && (! hostHeartbeatLive
            || currentEpoch == 0 || callbackOutputEpoch != currentEpoch))
            audiblePhase = Phase::armed; // no stale E claim after refusal/transport stop
        PostAppSnapshot view {presentPostAppPhase(audiblePhase, outcome.reason), outcome.reason,
                              currentEpoch, false};
        view.hearingApp = appRequested && audiblePhase == Phase::listening;
        view.matchPercent = listening() ? 100 : 0;
        view.selectedPid = choice.pid > 1 ? choice.pid : 0;
        view.hostLive = hostHeartbeatLive;
        view.awaitingAOutput = awaitingAEpoch != 0;
        view.pendingReturnEpoch = awaitingAEpoch;
        return view;
    }

private:
    Control lifecycle;
    Control::Outcome outcome {Phase::idle, Control::noAction, Control::Reason::none};
    std::uint64_t currentEpoch = 0;
    std::uint64_t awaitingAEpoch = 0; // display only, independent of quiescence and begin()
    bool changePending = false, appRequested = true;
    SourceEvidence choice {};

    bool isCurrent(std::uint64_t epoch) const noexcept
    {
        return epoch != 0 && epoch == currentEpoch;
    }
    bool sameSelectedSource(SourceEvidence candidate) const noexcept
    {
        return choice.pid > 1 && candidate.pid == choice.pid
            && candidate.birthSeconds == choice.birthSeconds && candidate.birthMicros == choice.birthMicros
            && candidate.verifiedSameUser;
    }

    Decision ignored(Request why) const noexcept
    {
        return {why, {outcome.phase, Control::noAction, outcome.reason}, false};
    }
    Decision begin(std::uint64_t epoch) noexcept
    {
        const auto started = apply(epoch, Event::startVerified);
        if ((started.effect.actions & Control::launch) == 0)
            return ignored(Request::unavailable);
        currentEpoch = epoch;
        appRequested = true;
        return started;
    }
    Decision apply(std::uint64_t epoch, Event event) noexcept
    {
        outcome = lifecycle.apply(epoch, event);
        if (outcome.phase == Phase::retiring || outcome.phase == Phase::idle)
            choice = {};
        const auto reverify = changePending && event == Event::quiescent && outcome.phase == Phase::idle;
        if (reverify)
            changePending = false;
        return {Request::accepted, outcome, reverify};
    }
};
}
