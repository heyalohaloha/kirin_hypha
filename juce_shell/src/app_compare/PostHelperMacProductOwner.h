#pragma once

#include "PostHelperMacWorkerSession.h"
#include "PostAppMatch.h"
#include "PostHelperWorkerDispatch.h"
#include <string>
#include <utility>

#if defined(__APPLE__)
namespace hypha::app_compare
{
// Serialized on the processor's non-RT worker. The processor must supply the
// current OS admission and the host's output/fence evidence. A message-thread
// action only queues in the mailbox; only this owner starts or reads a child.
class PostHelperMacProductOwner final
{
public:
    using Admission = PostHelperRefCommands::CaptureAdmission;
    struct Evidence
    {
        PostHelperAudioFormatOffer expected {};
        std::uint64_t maximumFrameAgeNs = 0, hostCallback = 0;
        bool receiverQuiescent = false, callbackFenced = false, hostLive = false;
        bool expectedSampled = false; // independently read in the published matching/listening state
        PostHelperAReturnWitness::Stamp ordinaryA {};
    };

    PostHelperMacProductOwner(PostHelperControlMailbox& productMailbox, RefOutput& productRoute,
                              std::uint64_t verifiedMailboxOwner, std::string productVersion)
        : mailbox(productMailbox), route(productRoute), mailboxOwner(verifiedMailboxOwner),
          version(std::move(productVersion)) {}
    PostHelperMacProductOwner(const PostHelperMacProductOwner&) = delete;
    PostHelperMacProductOwner& operator=(const PostHelperMacProductOwner&) = delete;

    void serviceOneTurn(Evidence evidence) noexcept
    {
        facts = evidence;
        nativePermission = Admission::unknown;
        if (shuttingDown || ! mailbox.ownsVerifiedGeneration(mailboxOwner))
        {
            (void) shutdownOneTurn(facts.callbackFenced);
            return;
        }

        // nextEpoch belongs to this owner and may never wrap/reuse a value.
        const auto candidate = lastEpoch == UINT64_MAX ? 0 : lastEpoch + 1;
        servicePostHelperControlRequest(mailbox, commands, *this, mailboxOwner, candidate,
                                       PostHelperBundleAdmission::verified);
        // Keep observing after releasing the child, including while a new
        // picker is opening. Only an ordinary A stamp can remove the hint.
        if (facts.ordinaryA.output == PostHelperAReturnWitness::Output::ordinaryUnityPostA)
            commands.observeReturnProof(facts.ordinaryA.epoch, facts.ordinaryA.callback,
                                        facts.hostCallback, facts.hostLive);
        // Dispatch may revoke a failed effect even in this same turn.
        // Do not process a previously valid child after that revocation.
        if (! mailbox.ownsVerifiedGeneration(mailboxOwner))
        {
            (void) shutdownOneTurn(facts.callbackFenced);
            return;
        }
        if (! child)
        {
            publish(); // verified idle or a terminal reason, not a live audition
            return;
        }
        if (child->state() == PostHelperMacWorkerSession::State::controlReady)
            serviceActive();
        if (! child || shuttingDown)
            return;
        if (child->state() != PostHelperMacWorkerSession::State::controlReady)
        {
            if (facts.ordinaryA.epoch == lastEpoch)
                child->observeOrdinaryReturn(facts.ordinaryA);
            publish();
            if (child->pollOwnedQuiescence(facts.callbackFenced))
            {
                match.reset();
                route.releaseMatchInputQuiescent();
                const auto finished = child->publishOwnedQuiescence(commands, facts.callbackFenced);
                child.reset();
                if (finished && finished->verifyForChange && candidate != 0)
                {
                    // Only the still-pending explicit Change can initiate a
                    // new epoch. Native launch re-verifies the deployed bundle.
                    const auto changed = commands.request(PostAppAction::choose, candidate,
                                                          PostHelperBundleAdmission::verified);
                    if (changed.result == PostAppRequestResult::accepted)
                        (void) dispatchPostHelperEffect(*this, candidate, changed.effect);
                }
                publish();
            }
            return;
        }
        publish();
    }

    // Non-RT teardown must finish before destroying this owner. Do not
    // keep a retired mailbox alive just to wait for a child or host callback.
    bool shutdownOneTurn(bool callbackFenced) noexcept
    {
        shuttingDown = true;
        disarmE(lastEpoch);
        mailbox.revoke(mailboxOwner);
        if (! child)
            return true;
        child->retire(route);
        if (! child->pollOwnedQuiescence(callbackFenced))
            return false;
        child.reset();
        return true;
    }

    bool controlSessionAuthenticated(std::uint64_t epoch) const noexcept
    {
        return ! shuttingDown && mailbox.ownsVerifiedGeneration(mailboxOwner)
            && child && child->controlSessionAuthenticated(epoch);
    }

    bool scheduleLaunch(std::uint64_t epoch) noexcept
    {
        using C = PostHelperLifecycle;
        if (shuttingDown || child || ! epoch || epoch <= lastEpoch
            || ! mailbox.ownsVerifiedGeneration(mailboxOwner))
            return false;
        lastEpoch = epoch;
        child.emplace(C::Outcome {C::Phase::starting, C::launch, C::Reason::none}, version, epoch);
        if (const auto ready = child->publishAuthenticatedChooser(commands))
            return dispatchPostHelperEffect(*this, epoch, ready->effect);
        (void) commands.observe(epoch, C::Event::launchFailed);
        return true; // the child still has to be collected by this owner
    }

    bool publishChooserReady(std::uint64_t epoch) const noexcept
    { return controlSessionAuthenticated(epoch) && lastEpoch == epoch; }

    bool scheduleChosenSource(std::uint64_t epoch) noexcept
    {
        if (! controlSessionAuthenticated(epoch))
            return false;
        return child->sendOwnerStart(commands, route);
    }

    bool enableEForCurrentEpoch(std::uint64_t epoch) noexcept
    {
        return controlSessionAuthenticated(epoch)
            && child->enableApprovedAudition(commands, route, nativePermission, facts.hostLive);
    }

    void disarmE(std::uint64_t epoch) noexcept
    {
        if (route.armedForIngress(epoch))
            route.stop();
    }

    bool scheduleRetire(std::uint64_t epoch) noexcept
    {
        if (! child || epoch != lastEpoch)
            return false;
        child->requestReturn(route, facts.hostCallback);
        return true;
    }

private:
    void serviceActive() noexcept
    {
        using C = PostHelperLifecycle;
        using Phase = PostAppSnapshot::Phase;
        if (! controlSessionAuthenticated(lastEpoch))
        {
            (void) shutdownOneTurn(facts.callbackFenced);
            return;
        }
        const auto before = commands.snapshot(true, false, 0);
        if (before.phase == Phase::choosing)
        {
            (void) child->pollConfirmedChoice(commands, route);
            // A verified selection is the one explicit request to compare.
            if (commands.snapshot(true, false, 0).phase == Phase::ready)
            {
                const auto start = commands.request(PostAppAction::start, lastEpoch, PostHelperBundleAdmission::verified);
                if (start.result != PostAppRequestResult::accepted
                    || ! dispatchPostHelperEffect(*this, lastEpoch, start.effect))
                    child->retire(route);
            }
        }
        else if (before.phase == Phase::matching || before.phase == Phase::listening)
        {
            using Native = PostHelperMacWorkerSession::NativeReadyState;
            const auto availability = child->pollNativeReady();
            if (availability == Native::pending || (availability == Native::verified && ! facts.expectedSampled))
                return; // the explicit Start can change the mailbox phase during this turn
            const auto native = child->nativeAudioOffer();
            const auto hello = child->admittedOffer();
            auto& expected = facts.expected;
            expected.controlEpoch = lastEpoch;
            expected.identity.sessionLow = hello.challengeLow;
            expected.identity.sessionHigh = hello.challengeHigh;
            expected.identity.generation = static_cast<std::uint32_t>(lastEpoch);
            if (availability == Native::unavailable
                || ! agreePostHelperAudioFormat(hello, native, expected, facts.maximumFrameAgeNs).rateHz)
            {
                // EOF, unknown native refusal and a mismatch are not reported
                // as explicit permission denial or protected source.
                const auto rejected = child->observeNativeUnavailable(commands);
                if (rejected.result != PostAppRequestResult::accepted
                    || ! dispatchPostHelperEffect(*this, lastEpoch, rejected.effect))
                    child->retire(route);
                return;
            }
            nativePermission = Admission::userPermitted;
            // Host liveness is independent of helper PCM. Once E was admitted,
            // losing the host heartbeat must disarm it before another read; a
            // resumed callback cannot reselect E on the old audition epoch.
            if (! facts.hostLive && commands.armedCurrentSource(lastEpoch))
            {
                const auto expired = commands.observe(lastEpoch, C::Event::timedOut);
                if (! dispatchPostHelperEffect(*this, lastEpoch, expired.effect))
                    child->retire(route);
                return;
            }
            if (commands.listening() && route.productFrameAccepted(lastEpoch))
                commands.syncSelection(route);
            if (! route.armedForIngress(lastEpoch) && commands.preparingCurrentSource(lastEpoch))
            {
                if (! facts.receiverQuiescent) return;
                if (! child->armApprovedIngress(commands, route, true, native, facts.expected,
                                                 facts.maximumFrameAgeNs, nativePermission))
                {
                    const auto failed = commands.observe(lastEpoch, C::Event::launchFailed);
                    if (! dispatchPostHelperEffect(*this, lastEpoch, failed.effect))
                        child->retire(route);
                    return;
                }
            }
            if (child->readAudio(route, nativePermission, facts.expected, facts.maximumFrameAgeNs)
                == PostHelperMacAudioPump::Result::retired)
            {
                const auto ending = child->ending();
                (void) commands.observe(lastEpoch, ending == C::Event::captureUnavailable
                    ? C::Event::ownerLost : ending);
                return;
            }
            if (const auto admitted = child->admitObservedAudio(commands, route, nativePermission))
                if (! dispatchPostHelperEffect(*this, lastEpoch, admitted->effect))
                    child->retire(route);
            if (commands.armedCurrentSource(lastEpoch) && controlSessionAuthenticated(lastEpoch)
                && ! serviceMatch())
                return;
            (void) child->observeAudibleCallback(commands, route, nativePermission, facts.hostLive);
        }
        if (child->state() != PostHelperMacWorkerSession::State::controlReady
            && commands.snapshot(true, false, 0).phase != Phase::recovering)
            (void) commands.observe(lastEpoch, C::Event::ownerLost);
    }

    bool serviceMatch() noexcept
    {
        using Event = PostHelperLifecycle::Event;
        using Result = PostAppMatch::Result;
        auto ending = Event::launchFailed;
        try
        {
            const auto now = PostAppMatch::Clock::now();
            if (! match) match.emplace(lastEpoch, now);
            switch (match->service(route, now))
            {
                case Result::pending:
                case Result::matched: return true;
                case Result::expired: ending = Event::timedOut; break;
                case Result::noSignal: ending = Event::noSignal; break;
                case Result::insufficientHeadroom: ending = Event::matchLimited; break;
                case Result::failed: break;
            }
        }
        catch (...) {} // A worker allocation failure must also release the tap.
        const auto rejected = commands.observe(lastEpoch, ending);
        if (! dispatchPostHelperEffect(*this, lastEpoch, rejected.effect))
            child->retire(route);
        return false;
    }

    void publish() noexcept
    {
        auto snapshot = commands.snapshot(true, facts.hostLive, route.observedOutputEpoch());
        if (snapshot.selectedPid > 1 && controlSessionAuthenticated(snapshot.generation))
        {
            snapshot.selectedName = child->displayName();
            if (route.productFrameAccepted(snapshot.generation))
            {
                const auto accepted = route.matchProgress();
                snapshot.matchPercent = accepted.percent;
                snapshot.dawTicks = accepted.dawTicks;
                snapshot.appTicks = accepted.appTicks;
            }
        }
        mailbox.publish(mailboxOwner, snapshot);
    }

    PostHelperControlMailbox& mailbox;
    RefOutput& route;
    const std::uint64_t mailboxOwner;
    const std::string version;
    PostHelperRefCommands commands;
    std::optional<PostHelperMacWorkerSession> child;
    std::optional<PostAppMatch> match;
    Evidence facts {};
    Admission nativePermission = Admission::unknown;
    std::uint64_t lastEpoch = 0;
    bool shuttingDown = false;
};
}
#endif
