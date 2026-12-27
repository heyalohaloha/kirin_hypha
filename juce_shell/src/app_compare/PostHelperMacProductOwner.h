#pragma once
#include <cstdio>
#include "PostHelperFirstCommandWait.h"

#include "PostHelperMacWorkerSession.h"
#include "PostAppMatch.h"
#include "PostHelperWorkerDispatch.h"
#include "PostHelperSourceReplacement.h"
#include <algorithm>
#include <memory>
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
        std::uint32_t hostRateHz = 0; // DAW rate; the helper may capture at another
        std::uint64_t hostFormatGeneration = 0; // the DAW prepare that rate belongs to
        bool receiverQuiescent = false, callbackFenced = false, hostLive = false;
        bool expectedSampled = false; // independently read in the published matching/listening state
        PostHelperAReturnWitness::Stamp ordinaryA {};
        std::uint64_t idleDismissal = 0;
    };

    PostHelperMacProductOwner(PostHelperControlMailbox& productMailbox, RefOutput& productRoute,
                              std::uint64_t verifiedMailboxOwner, std::string productVersion)
        : mailbox(productMailbox), route(productRoute), mailboxOwner(verifiedMailboxOwner),
          version(std::move(productVersion)),
          replacement(productRoute, [this, sent = version](std::uint64_t epoch)
          {
              using C = PostHelperLifecycle;
              return std::make_unique<PostHelperMacWorkerSession>(
                  C::Outcome {C::Phase::starting, C::launch, C::Reason::none}, sent, epoch, qosResult);
          }) {}
    PostHelperMacProductOwner(const PostHelperMacProductOwner&) = delete;
    PostHelperMacProductOwner& operator=(const PostHelperMacProductOwner&) = delete;

    // A released child alone is not idle: keep polling while ordinary A is
    // unproven, or while a new request is in flight.
    int qosResult = -1;
    bool canWaitForCommand() const noexcept
    {
        const auto state = commands.snapshot(true, false, 0);
        return postHelperMayWaitIdle (mailbox.ownsVerifiedGeneration(mailboxOwner), shuttingDown,
                                      child != nullptr || replacement.busy(Replacement::Clock::now()),
                                      state.phase == PostAppSnapshot::Phase::idle,
                                      state.pendingReturnEpoch != 0);
    }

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
        const auto candidate = issuedEpoch == UINT64_MAX ? 0 : issuedEpoch + 1;
        servicePostHelperControlRequest(mailbox, commands, *this, mailboxOwner, candidate,
                                       PostHelperBundleAdmission::verified,
            [this, candidate](PostAppAction action) noexcept
            {
                const bool consumed = replacement.intercept(action, commands,
                    controlSessionAuthenticated(lastEpoch), candidate, Replacement::Clock::now());
                issuedEpoch = std::max(issuedEpoch, replacement.epoch());
                return consumed;
            });
        // Keep observing after releasing the child, including while a new
        // picker is opening. A fenced idle timeout only dismisses the hint.
        if (facts.ordinaryA.output == PostHelperAReturnWitness::Output::ordinaryUnityPostA || facts.idleDismissal)
            commands.observeReturnProof(facts.ordinaryA.epoch, facts.ordinaryA.callback,
                                        facts.hostCallback, facts.hostLive, facts.idleDismissal);
        // Dispatch may revoke a failed effect even in this same turn.
        // Do not process a previously valid child after that revocation.
        if (! mailbox.ownsVerifiedGeneration(mailboxOwner))
        {
            (void) shutdownOneTurn(facts.callbackFenced);
            return;
        }
        replacement.service(Replacement::Clock::now(), issuedEpoch == UINT64_MAX ? 0 : issuedEpoch + 1);
        issuedEpoch = std::max(issuedEpoch, replacement.epoch());
        if (child && child->state() == PostHelperMacWorkerSession::State::controlReady)
            replacement.commit(commands, *this, lastEpoch);
        if (! child)
            replacement.adopt(commands, *this);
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
        replacement.cancel();
        replacement.service(Replacement::Clock::now());
        if (child)
        {
            child->retire(route);
            if (! child->pollOwnedQuiescence(callbackFenced))
                return false;
            child.reset();
        }
        return ! replacement.occupied();
    }

    bool controlSessionAuthenticated(std::uint64_t epoch) const noexcept
    {
        return ! shuttingDown && mailbox.ownsVerifiedGeneration(mailboxOwner)
            && child && child->controlSessionAuthenticated(epoch);
    }

    bool scheduleLaunch(std::uint64_t epoch) noexcept
    {
        using C = PostHelperLifecycle;
        if (shuttingDown || child || replacement.occupied() || ! epoch || epoch <= lastEpoch
            || ! mailbox.ownsVerifiedGeneration(mailboxOwner))
            return false;
        lastEpoch = epoch;
        issuedEpoch = std::max(issuedEpoch, epoch);
        try
        {
            child = std::make_unique<PostHelperMacWorkerSession>(
                C::Outcome {C::Phase::starting, C::launch, C::Reason::none}, version, epoch, qosResult);
        }
        catch (...) { return false; }
        if (const auto ready = child->publishAuthenticatedChooser(commands))
            return dispatchPostHelperEffect(*this, epoch, ready->effect);
        (void) commands.observe(epoch, child->ending() == C::Event::helperOutdated
            ? C::Event::helperOutdated : C::Event::launchFailed);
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
        // A stopped DAW is selected once it calls again (serviceActive), not ended.
        return controlSessionAuthenticated(epoch)
            && (! facts.hostLive || child->enableApprovedAudition(commands, route, nativePermission, true));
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

    PostHelperMacWorkerSession& adoptSession(std::unique_ptr<PostHelperMacWorkerSession> next,
                                             std::uint64_t epoch) noexcept
    {
        lastEpoch = epoch;
        child = std::move(next);
        return *child;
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
            startWhenReady();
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
            if (availability == Native::verified
                && confirmedMacOutputDeviceChange(hello, native, expected, facts.maximumFrameAgeNs))
            {
                const auto changed = commands.observe(lastEpoch, C::Event::outputDeviceChanged);
                if (changed.result != PostAppRequestResult::accepted
                    || ! dispatchPostHelperEffect(*this, lastEpoch, changed.effect))
                    child->retire(route);
                return;
            }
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
            // Host liveness is independent of helper PCM. Once E was audible,
            // losing the host heartbeat must disarm it before another read; a
            // resumed callback cannot reselect E on the old audition epoch.
            if (macHostSilenceEndsComparison(facts.hostLive,
                    commands.listening() || route.everHeard(lastEpoch)))
            {
                const auto expired = commands.observe(lastEpoch, C::Event::timedOut);
                noteAppDeadline("host-stopped-after-heard");
                if (! dispatchPostHelperEffect(*this, lastEpoch, expired.effect))
                    child->retire(route);
                return;
            }
            if (commands.listening() && route.productFrameAccepted(lastEpoch))
                commands.syncSelection(route);
            if (! route.armedForIngress(lastEpoch) && commands.preparingCurrentSource(lastEpoch))
            {
                // An unknown DAW rate (mid-prepare) waits for the next tick.
                if (! facts.receiverQuiescent || facts.hostRateHz == 0) return;
                if (! child->armApprovedIngress(commands, route, true, native, facts.expected,
                                                 facts.maximumFrameAgeNs, nativePermission, facts.hostRateHz,
                                                 facts.hostFormatGeneration))
                {
                    const auto failed = commands.observe(lastEpoch,
                        child->ending() == C::Event::unsupportedHostRate ? C::Event::unsupportedHostRate
                                                                         : C::Event::launchFailed);
                    if (! dispatchPostHelperEffect(*this, lastEpoch, failed.effect))
                        child->retire(route);
                    return;
                }
            }
            if (child->readAudio(route, nativePermission, facts.expected, facts.maximumFrameAgeNs,
                                 facts.hostRateHz, facts.hostFormatGeneration) == PostHelperMacAudioPump::Result::retired)
            {
                const auto ending = child->ending();
                (void) commands.observe(lastEpoch, ending == C::Event::captureUnavailable
                    ? C::Event::ownerLost : ending);
                return;
            }
            if (const auto admitted = child->admitObservedAudio(commands, route, nativePermission))
                if (! dispatchPostHelperEffect(*this, lastEpoch, admitted->effect))
                    child->retire(route);
            // Still matching: the DAW stopped calling when the app's sound arrived, or since.
            if (facts.hostLive && ! commands.listening() && commands.armedCurrentSource(lastEpoch)
                && child->receivedFirstCurrentFrame(route, lastEpoch, nativePermission))
                (void) child->enableApprovedAudition(commands, route, nativePermission, true);
            if (commands.armedCurrentSource(lastEpoch) && controlSessionAuthenticated(lastEpoch)
                && ! serviceMatch())
                return;
            (void) child->observeAudibleCallback(commands, route, nativePermission, facts.hostLive);
        }
        if (child->state() != PostHelperMacWorkerSession::State::controlReady
            && commands.snapshot(true, false, 0).phase != Phase::recovering)
            (void) commands.observe(lastEpoch, C::Event::ownerLost);
    }

public:
    // A verified selection is the one explicit request to compare.
    void startWhenReady() noexcept
    {
        using Phase = PostAppSnapshot::Phase;
        if (commands.snapshot(true, false, 0).phase == Phase::ready)
        {
            const auto start = commands.request(PostAppAction::start, lastEpoch, PostHelperBundleAdmission::verified);
            if (start.result != PostAppRequestResult::accepted
                || ! dispatchPostHelperEffect(*this, lastEpoch, start.effect))
                child->retire(route);
        }
    }

private:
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
        // A previously verified label is display-only and bound to the exact immutable
        // selection; transient control loss cannot erase it or authorize any audio.
        if (child && snapshot.selectedPid > 1)
            snapshot.selectedName = child->displayNameFor(snapshot.generation,snapshot.selectedPid);
        if (snapshot.selectedPid > 1 && controlSessionAuthenticated(snapshot.generation))
        {
            if (route.productFrameAccepted(snapshot.generation))
            {
                const auto accepted = route.matchProgress();
                snapshot.matchPercent = accepted.percent;
                snapshot.dawTicks = accepted.dawTicks;
                snapshot.appTicks = accepted.appTicks;
            }
        }
        if (snapshot.phase != PostAppSnapshot::Phase::recovering)
            snapshot.replacementFailure = replacement.notice(Replacement::Clock::now());
        mailbox.publish(mailboxOwner, snapshot);
    }

    PostHelperControlMailbox& mailbox;
    RefOutput& route;
    const std::uint64_t mailboxOwner;
    const std::string version;
    PostHelperRefCommands commands;
    std::unique_ptr<PostHelperMacWorkerSession> child;
    using Replacement = PostHelperSourceReplacement<PostHelperMacWorkerSession>;
    Replacement replacement; // the second chooser, only while a comparison is kept
    std::optional<PostAppMatch> match;
    Evidence facts {};
    Admission nativePermission = Admission::unknown;
    std::uint64_t lastEpoch = 0, issuedEpoch = 0;
    bool shuttingDown = false;
};
}
#endif
