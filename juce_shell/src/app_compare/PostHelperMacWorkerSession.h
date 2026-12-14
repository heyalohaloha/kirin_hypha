#pragma once

#include "PostHelperMacAudioPump.h"
#include "PostHelperAudioFormatAgreement.h"
#include "PostHelperAReturnWitness.h"
#include "PostHelperNativeReady.h"

#if defined(__APPLE__)
#include <cassert>
#include <cerrno>
#include <chrono>
#include <sys/socket.h>
#include <optional>

namespace hypha::app_compare
{
PostAppSnapshot::DisplayName postAppDisplayName(int pid) noexcept;

// One lifetime on the native product worker. The caller retains this owner
// through retiring, polling it until quiescent before allowing destruction.
// This class is not instantiated by the processor until the real product
// helper has its signed receiver and the independently admitted format.
class PostHelperMacWorkerSession final
{
public:
    enum class State { unavailable, controlReady, retiring, quiescent };

    PostHelperMacWorkerSession(PostHelperLifecycle::Outcome decision,
                               std::string_view version, std::uint64_t generation) noexcept
        : epoch(generation), channel(launchPostHelperMac(epoch != 0 ? decision
                                             : PostHelperLifecycle::Outcome {}, version))
    {
        if (channel.state != PostHelperMacLaunch::State::spawnedNotAdmitted)
            return;
        const auto child = readPostHelperSpawnIdentity(channel.pid);
        if (verifyPostHelperMacHello(channel, child, epoch))
            state_ = State::controlReady;
        else
        {
            closePostHelperMacChannel(channel);
            state_ = State::retiring;
        }
    }
    ~PostHelperMacWorkerSession()
    {
        // Unexpected teardown still stops access to its private channel.
        // A normal owner keeps the worker alive for pollRetired().
        const bool drainedByOwner = state_ == State::unavailable || state_ == State::quiescent;
        closePostHelperMacChannel(channel);
        (void) pollPostHelperMacRetired(channel);
        assert(drainedByOwner);
        (void) drainedByOwner;
    }
    PostHelperMacWorkerSession(const PostHelperMacWorkerSession&) = delete;
    PostHelperMacWorkerSession& operator=(const PostHelperMacWorkerSession&) = delete;

    State state() const noexcept { return state_; }
    bool controlSessionAuthenticated(std::uint64_t generation) const noexcept
    {
        return state_ == State::controlReady && generation == epoch
            && channel.controlAuthenticated(generation);
    }

    PostHelperHello admittedOffer() const noexcept
    { return controlSessionAuthenticated(epoch) ? channel.admittedHello : PostHelperHello {}; }

    // The non-RT owner must publish this transition before reading a
    // selection. Authentication alone permits showing the chooser, not E.
    std::optional<PostHelperRefCommands::Decision> publishAuthenticatedChooser(
        PostHelperRefCommands& owner) noexcept
    {
        using Control = PostHelperLifecycle;
        if (! controlSessionAuthenticated(epoch) || chooserPublished)
            return {};
        const auto step = owner.observe(epoch, Control::Event::helloVerified);
        if (step.result != PostAppRequestResult::accepted
            || step.effect.phase != Control::Phase::choosing || step.effect.actions != Control::choose)
            return {};
        chooserPublished = true;
        return step;
    }

    // Called by the worker after the chooser result is expected. A transport
    // failure, stale PID or command error cancels both sides of this epoch.
    PostHelperChoiceRead pollConfirmedChoice(PostHelperRefCommands& owner, RefOutput& route) noexcept
    {
        using Result = PostHelperChoiceRead;
        if (! controlSessionAuthenticated(epoch) || ! chooserPublished)
            return Result::retired;
        PostHelperSelection report {};
        const auto step = pollVerifiedPostHelperChoice(channel, epoch, report);
        if (step == Result::idle || step == Result::pending)
            return step;
        if (step == Result::cancelled)
        {
            (void) owner.observeChoiceCancelled(epoch);
            retire(route);
            return step;
        }
        if (step != Result::confirmed || ! verifyPostHelperMacSource(channel, epoch, report)
            || owner.observeChoice(epoch, {static_cast<int>(report.pid), report.birthSeconds,
                report.birthMicros, true, true}).result != PostAppRequestResult::accepted)
        {
            retire(route);
            return Result::retired;
        }
        selectedSource = report;
        const auto label = postAppDisplayName(static_cast<int>(report.pid));
        if (verifyPostHelperMacSource(channel, epoch, report))
            selectedName = label;
        return Result::confirmed;
    }

    const PostAppSnapshot::DisplayName& displayName() const noexcept { return selectedName; }

    // The owner's separate explicit start moved it into preparing. Do not
    // prime E or set a consent flag here; the first approved block is later.
    bool sendOwnerStart(PostHelperRefCommands& owner, RefOutput& route) noexcept
    {
        if (! controlSessionAuthenticated(epoch) || ! owner.preparingCurrentSource(epoch))
            return false;
        if (! verifyPostHelperMacSource(channel, epoch, selectedSource)
            || ! sendVerifiedPostHelperStart(channel, epoch))
        {
            // A failed one-shot write ends this choice, not the mailbox. Keep
            // the entry available for a fresh explicit choice after reaping.
            const auto event = postHelperSourceExited(selectedSource) ? Event::sourceClosed
                : readPostHelperSpawnIdentity(channel.pid).pid <= 1 ? Event::helperClosed : Event::launchFailed;
            (void) owner.observe(epoch, event);
            retire(route);
            return true;
        }
        nativeStartDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        return true;
    }

    using Event = PostHelperLifecycle::Event;
    Event ending() const noexcept { return failure; }

    enum class NativeReadyState { pending, verified, unavailable };

    NativeReadyState pollNativeReady() noexcept
    {
        if (! controlSessionAuthenticated(epoch) || ! channel.authorizedStart)
            return unavailable(Event::ownerLost);
        if (! verifyPostHelperMacSource(channel, epoch, selectedSource))
            return unavailable(postHelperSourceExited(selectedSource) ? Event::sourceClosed : Event::captureUnavailable);
        const auto now = std::chrono::steady_clock::now();
        if (nativeReadyReceipt)
        {
            if (! approvedIngress && now >= nativeStartDeadline) return unavailable(Event::timedOut);
            return NativeReadyState::verified;
        }
        if (now >= nativeStartDeadline || (nativeReadyFilled && now >= nativeReadyFrameDeadline))
            return unavailable(Event::timedOut);
        const auto got = ::recv(channel.fd, nativeReadyBytes.data() + nativeReadyFilled,
                                nativeReadyBytes.size() - nativeReadyFilled, MSG_DONTWAIT);
        if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return NativeReadyState::pending;
        if (got == 0) return unavailable(Event::helperClosed);
        if (got < 0) return unavailable(Event::captureUnavailable);
        if (nativeReadyFilled == 0) nativeReadyFrameDeadline = now + std::chrono::milliseconds(250);
        nativeReadyFilled += static_cast<std::size_t>(got);
        const auto completedAt = std::chrono::steady_clock::now();
        if (completedAt >= nativeStartDeadline || completedAt >= nativeReadyFrameDeadline)
            return unavailable(Event::timedOut);
        if (nativeReadyFilled != nativeReadyBytes.size()) return NativeReadyState::pending;
        // The verified child may already have exited after sending its last
        // refusal. A refusal can only stop this exact session, never arm it.
        switch (readNativeRefusal(nativeReadyBytes, channel.admittedHello))
        {
            case NativeRefusal::permission: return unavailable(Event::permissionDenied);
            case NativeRefusal::startFailure: return unavailable(Event::launchFailed);
            case NativeRefusal::captureUnavailable: return unavailable(Event::captureUnavailable);
            case NativeRefusal::invalid: break;
        }
        PostHelperNativeReady receipt {};
        if (! readPostHelperNativeReady(nativeReadyBytes.data(), nativeReadyBytes.size(),
                                       channel.admittedHello, receipt)
            || ! verifyRunningPostHelper(channel.admittedChild)
            || ! verifyPostHelperMacSource(channel, epoch, selectedSource))
            return unavailable(Event::captureUnavailable);
        nativeReadyReceipt = receipt;
        return NativeReadyState::verified;
    }

    PostHelperRefCommands::Decision observeNativeUnavailable(PostHelperRefCommands& owner) noexcept
    {
        // Bind a generic failure to the already accepted selection before
        // retirement clears it. This fact can stop, never authorize capture.
        using Ending = PostHelperRefCommands::CaptureEnding;
        const auto& source = selectedSource;
        if (failure != Event::captureUnavailable && failure != Event::permissionDenied)
            return owner.observe(epoch, failure);
        return owner.observeCaptureEnded(epoch,
            {static_cast<int>(source.pid), source.birthSeconds, source.birthMicros, true, true},
            failure == Event::permissionDenied ? Ending::permissionDenied : Ending::stoppedOrUnknown);
    }

    PostHelperAudioFormatOffer nativeAudioOffer() const noexcept
    {
        if (! nativeReadyReceipt || ! controlSessionAuthenticated(epoch)) return {};
        const auto& ready = *nativeReadyReceipt;
        using Layout = kirin::app_compare::wire::Layout;
        return {epoch, {channel.admittedHello.challengeLow, channel.admittedHello.challengeHigh,
                        static_cast<std::uint32_t>(epoch), ready.formatGeneration},
                ready.rateHz, ready.clockDomain, ready.channels == 1 ? Layout::mono : Layout::stereoLR};
    }

    // This is a separate non-RT admission step, never derived from PCM.
    // The caller must own the quiescent receiver; an earlier active route
    // cannot be replaced by a format offer or another generation.
    bool armApprovedIngress(const PostHelperRefCommands& owner, RefOutput& route,
                            bool receiverQuiescent,
                            PostHelperAudioFormatOffer offered,
                            PostHelperAudioFormatOffer independentlyExpected,
                            std::uint64_t maximumAgeNs,
                            PostHelperRefCommands::CaptureAdmission permission) noexcept
    {
        using Admission = PostHelperRefCommands::CaptureAdmission;
        if (! receiverQuiescent || route.armed() || approvedIngress || ! nativeReadyReceipt
            || permission != Admission::userPermitted || ! owner.preparingCurrentSource(epoch)
            || ! controlSessionAuthenticated(epoch) || ! channel.authorizedStart
            || ! verifyPostHelperMacSource(channel, epoch, selectedSource))
            return false;
        const auto agreed = agreePostHelperAudioFormat(channel.admittedHello, offered,
                                                        independentlyExpected, maximumAgeNs);
        const RefOutput::Format format {agreed.id, agreed.rateHz, agreed.clockDomain,
                                         agreed.layout, agreed.maximumAgeNs};
        if (! format.rateHz || ! route.armQuiescent(format, epoch, true))
            return false;
        approvedIngress.emplace(format);
        return true;
    }

    // Once the same lifetime has a separately selected source, OS consent,
    // and an armed private receiver, the existing pump may handle one turn.
    PostHelperMacAudioPump::Result readAudio(RefOutput& route,
                                            PostHelperRefCommands::CaptureAdmission permission,
                                            PostHelperAudioFormatOffer expected,
                                            std::uint64_t maximumAgeNs) noexcept
    {
        using Result = PostHelperMacAudioPump::Result;
        using Admission = PostHelperRefCommands::CaptureAdmission;
        if (state_ != State::controlReady || ! channel.controlAuthenticated(epoch))
            return Result::inactive;
        if (permission == Admission::permissionDenied || permission == Admission::protectedAudio)
        {
            retire(route);
            return Result::retired;
        }
        if (! approvedIngress || ! route.armedForIngress(epoch))
            return Result::inactive;
        if (! stillMatchesPostHelperAudioFormat(*approvedIngress, epoch, expected, maximumAgeNs)
            || ! verifyPostHelperMacSource(channel, epoch, selectedSource))
        {
            retire(route);
            return Result::retired;
        }
        const auto result = audio.service(channel, epoch, route, *approvedIngress, permission);
        if (result == Result::retired)
        {
            failure = postHelperSourceExited(selectedSource) ? Event::sourceClosed : audio.ending();
            retire(route);
        }
        return result;
    }

    // OS admission and audio must be witnessed by the owner independently.
    // Only then publish this identity's same-epoch readiness to the control state.
    std::optional<PostHelperRefCommands::Decision> admitObservedAudio(
                           PostHelperRefCommands& owner, RefOutput& route,
                           PostHelperRefCommands::CaptureAdmission permission) noexcept
    {
        if (! owner.preparingCurrentSource(epoch)
            || ! verifyPostHelperMacSource(channel, epoch, selectedSource)
            || ! receivedFirstCurrentFrame(route, epoch, permission))
            return {};
        const auto& source = selectedSource;
        const auto decision = owner.observeCaptureReady(epoch,
            {static_cast<int>(source.pid), source.birthSeconds, source.birthMicros, true, true},
            permission, true);
        // The control owner applies the allowE effect when it sees the command
        // state change. This worker never selects E as a side-effect of receive().
        if (decision.result != PostAppRequestResult::accepted)
            return {};
        return decision;
    }

    // Only the application of the admitted allowE effect may select this
    // route. This remains distinct from the callback reporting actual output.
    bool enableApprovedAudition(const PostHelperRefCommands& owner, RefOutput& route,
                                PostHelperRefCommands::CaptureAdmission permission,
                                bool hostHeartbeatLive) noexcept
    {
        const bool allowed = hostHeartbeatLive && approvedIngress && owner.armedCurrentSource(epoch)
            && receivedFirstCurrentFrame(route, epoch, permission)
            && verifyPostHelperMacSource(channel, epoch, selectedSource);
        if (route.armedForIngress(epoch))
            route.select(allowed);
        return allowed;
    }

    std::optional<PostHelperRefCommands::Decision> observeAudibleCallback(
                      PostHelperRefCommands& owner, const RefOutput& route,
                      PostHelperRefCommands::CaptureAdmission permission,
                      bool hostHeartbeatLive) noexcept
    {
        if (! hostHeartbeatLive || ! owner.armedCurrentSource(epoch)
            || ! receivedFirstCurrentFrame(route, epoch, permission)
            || route.observedOutputEpoch() != epoch
            || ! verifyPostHelperMacSource(channel, epoch, selectedSource))
            return {};
        const auto observed = owner.observeAudioOutput(epoch, hostHeartbeatLive);
        if (observed.result != PostAppRequestResult::accepted)
            return {};
        return observed;
    }

    // Separate from callback-output evidence: this can unblock observeCaptureReady
    // only with the worker's still-current source/consent evidence.
    bool receivedFirstCurrentFrame(const RefOutput& route, std::uint64_t generation,
                                   PostHelperRefCommands::CaptureAdmission permission) const noexcept
    {
        return permission == PostHelperRefCommands::CaptureAdmission::userPermitted
            && controlSessionAuthenticated(generation)
            && audio.currentLeaseIsLive(generation)
            && route.productFrameAccepted(generation);
    }

    // Single worker; owner is exact. Disarm only our active generation before
    // closing our fd. No OS signal or contact with a different helper.
    void retire(RefOutput& route) noexcept
    {
        if (state_ != State::controlReady)
            return;
        if (route.armedForIngress(epoch))
            route.stop();
        (void) requestVerifiedPostHelperClose(channel, epoch);
        closePostHelperMacChannel(channel);
        selectedSource = {};
        approvedIngress.reset();
        state_ = State::retiring;
    }

    // The A-return witness is not the child's exit. An exact, later host
    // callback must have used ordinary unity POST A; stopping E alone is
    // never announced as audible A. Retirement still happens if no audio
    // callback is available (for example when the DAW is paused).
    void requestReturn(RefOutput& route, std::uint64_t latestHostCallback) noexcept
    {
        if (state_ != State::controlReady)
            return;
        (void) aReturn.begin(epoch, latestHostCallback);
        retire(route);
    }

    bool observeOrdinaryReturn(PostHelperAReturnWitness::Stamp stamp) noexcept
    {
        if (state_ != State::retiring && state_ != State::quiescent)
            return false;
        return aReturn.observe(stamp);
    }

    bool returnedToOrdinaryA(std::uint64_t latestHostCallback, bool heartbeatLive) const noexcept
    {
        return aReturn.corroborates(epoch, latestHostCallback, heartbeatLive);
    }

    // The processor keeps this owner until its callback can no longer read
    // the previous generation. Child quiescence alone cannot permit rearm.
    bool pollOwnedQuiescence(bool callbackFenced) noexcept
    {
        return pollRetired() && callbackFenced;
    }

    std::optional<PostHelperRefCommands::Decision> publishOwnedQuiescence(
        PostHelperRefCommands& owner, bool callbackFenced) noexcept
    {
        using Control = PostHelperLifecycle;
        if (quiescencePublished || ! pollOwnedQuiescence(callbackFenced))
            return {};
        // Quiescence frees this session, not the command owner's pending
        // DAW display hint. That survives child.reset() and a later picker.
        const auto step = owner.observe(epoch, Control::Event::quiescent);
        if (step.result != PostAppRequestResult::accepted || step.effect.phase != Control::Phase::idle)
            return {};
        quiescencePublished = true;
        return step;
    }

    bool pollRetired() noexcept
    {
        if (state_ != State::retiring)
            return state_ == State::unavailable || state_ == State::quiescent;
        if (! pollPostHelperMacRetired(channel))
            return false;
        state_ = State::quiescent;
        return true;
    }

private:
    NativeReadyState unavailable(Event event) noexcept
    {
        failure = event;
        return NativeReadyState::unavailable;
    }
    Event failure = Event::captureUnavailable;
    NativeReceipt nativeReadyBytes {};
    std::size_t nativeReadyFilled = 0;
    std::chrono::steady_clock::time_point nativeStartDeadline {}, nativeReadyFrameDeadline {};
    std::optional<PostHelperNativeReady> nativeReadyReceipt;
    const std::uint64_t epoch;
    PostHelperMacLaunch channel;
    PostHelperMacAudioPump audio;
    PostHelperSelection selectedSource {};
    PostAppSnapshot::DisplayName selectedName {};
    std::optional<RefOutput::Format> approvedIngress;
    PostHelperAReturnWitness aReturn;
    State state_ = State::unavailable;
    bool chooserPublished = false, quiescencePublished = false;
};
}
#endif
