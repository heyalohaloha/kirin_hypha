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
            case PostAppAction::start:
                if (outcome.phase != Phase::ready)
                    return ignored(Request::busy);
                return apply(currentEpoch, Event::startChosen);
            case PostAppAction::change:
                if (outcome.phase == Phase::idle || outcome.phase == Phase::retiring)
                    return ignored(Request::busy);
                changePending = true;
                return apply(currentEpoch, Event::returnRequested);
            case PostAppAction::returnToA:
            case PostAppAction::stop:
                changePending = false;
                if (outcome.phase == Phase::idle || outcome.phase == Phase::retiring)
                    return ignored(Request::busy);
                return apply(currentEpoch, action == PostAppAction::returnToA
                    ? Event::returnRequested : Event::stop);
        }
        return ignored(Request::unavailable);
    }

    Decision observe(std::uint64_t epoch, Event event) noexcept
    {
        if (epoch == 0 || epoch != currentEpoch || event == Event::startVerified
            || event == Event::startChosen || event == Event::returnRequested || event == Event::stop)
            return ignored(Request::unavailable);
        switch (event)
        {
            case Event::permissionDenied:
            case Event::helperClosed:
            case Event::launchFailed:
            case Event::timedOut:
            case Event::ownerLost: changePending = false; break;
            default: break;
        }
        return apply(epoch, event);
    }

    PostAppSnapshot snapshot(bool ownerAvailable, bool hostHeartbeatLive,
                             std::uint64_t callbackOutputEpoch) const noexcept
    {
        if (! ownerAvailable)
            return {};
        auto audiblePhase = outcome.phase;
        if (audiblePhase == Phase::listening && (! hostHeartbeatLive
            || currentEpoch == 0 || callbackOutputEpoch != currentEpoch))
            audiblePhase = Phase::armed; // no stale E claim after refusal/transport stop
        return {presentPostAppPhase(audiblePhase, outcome.reason), outcome.reason,
                currentEpoch, false};
    }

private:
    Control lifecycle;
    Control::Outcome outcome {Phase::idle, Control::noAction, Control::Reason::none};
    std::uint64_t currentEpoch = 0;
    bool changePending = false;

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
        return started;
    }
    Decision apply(std::uint64_t epoch, Event event) noexcept
    {
        outcome = lifecycle.apply(epoch, event);
        const auto reverify = changePending && event == Event::quiescent && outcome.phase == Phase::idle;
        if (reverify)
            changePending = false;
        return {Request::accepted, outcome, reverify};
    }
};
}
