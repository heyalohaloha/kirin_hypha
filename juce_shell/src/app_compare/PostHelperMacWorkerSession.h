#pragma once

#include "PostAppWaitPolicy.h"
#include "PostHelperMacAudioPump.h"
#include "PostHelperAudioFormatAgreement.h"
#include "PostHelperAReturnWitness.h"
#include "PostHelperNativeReady.h"
#include "PostAppRateConverter.h"

#if defined(__APPLE__)
#include <cassert>
#include <cstdio>
#include <cerrno>
#include <chrono>
#include <sys/socket.h>
#include <optional>
#include <memory>

namespace hypha::app_compare
{
PostAppSnapshot::DisplayName postAppDisplayName(int pid) noexcept;
void bringPostHelperPickerForward(PostHelperSpawnIdentity child, std::weak_ptr<const bool> live) noexcept;

// One lifetime on the native product worker. The caller retains this owner
// through retiring, polling it until quiescent before allowing destruction.
// This class is not instantiated by the processor until the real product
// helper has its signed receiver and the independently admitted format.
class PostHelperMacWorkerSession final
{
public:
    enum class State { unavailable, controlReady, retiring, quiescent };

    PostHelperMacWorkerSession(PostHelperLifecycle::Outcome decision,
                               std::string_view version, std::uint64_t generation, int qosResult = -1) noexcept
        : epoch(generation), channel(launchPostHelperMac(epoch != 0 ? decision
                                             : PostHelperLifecycle::Outcome {}, version, qosResult))
    {
        if (channel.state == PostHelperMacLaunch::State::bundleRejected && outdatedHelper (channel.bundle))
            failure = PostHelperLifecycle::Event::helperOutdated; // replaced after the start-up check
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
        if (!rememberChoice(report)) { retire(route); return Result::retired; }
        return Result::confirmed;
    }

    // The same read for a chooser opened beside a running comparison: the pick is only
    // recorded. No command state or audio route belongs to this child until adopted.
    PostHelperChoiceRead pollAlongsideChoice() noexcept
    {
        if (! controlSessionAuthenticated(epoch) || chooserPublished)
            return PostHelperChoiceRead::retired;
        PostHelperSelection report {};
        const auto step = pollVerifiedPostHelperChoice(channel, epoch, report);
        if (step == PostHelperChoiceRead::confirmed && !rememberChoice(report))
            return PostHelperChoiceRead::retired;
        return step;
    }
    #include "PostHelperMacWorkerNotes.h"
    bool pickerPresentationReported() const noexcept { return channel.pickerShown; }
    bool chosenSourceCurrent() const noexcept
    { return verifyPostHelperMacSource(channel, epoch, selectedSource); }
    bool adoptChoice(PostHelperRefCommands& owner) noexcept
    {
        return controlSessionAuthenticated(epoch) && chooserPublished && chosenSourceCurrent()
            && owner.observeChoice(epoch, {static_cast<int>(selectedSource.pid), selectedSource.birthSeconds,
                selectedSource.birthMicros, true, true}).result == PostAppRequestResult::accepted;
    }

    PostAppSnapshot::DisplayName displayNameFor(std::uint64_t generation,std::int64_t pid) const noexcept
    { return generation==epoch && pid>1 && pid==selectedDisplayPid ? selectedName : PostAppSnapshot::DisplayName{}; }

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
        audio.alive.start(std::chrono::steady_clock::now());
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
        const bool receiptStarted = nativeReadyFrameDeadline != std::chrono::steady_clock::time_point {};
        if (macNativeStartExpired(nativeReadyReceipt.has_value(), approvedIngress.has_value(),
                                  receiptStarted ? nativeReadyFilled : 0,
                                  now, nativeReadyFrameDeadline, nativeArmDeadline))
            return timedOutNative(nativeReadyReceipt ? "native-arm" : "native-ready-partial");
        if (nativeReadyReceipt) return NativeReadyState::verified;
        const auto got = ::recv(channel.fd, nativeReadyBytes.data() + nativeReadyFilled,
                                nativeReadyBytes.size() - nativeReadyFilled, MSG_DONTWAIT);
        if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return audio.alive.expired(now) ? timedOutNative("native-helper-heartbeat") : NativeReadyState::pending;
        if (got == 0) return unavailable(Event::helperClosed);
        if (got < 0) return unavailable(Event::captureUnavailable);
        nativeReadyFilled += static_cast<std::size_t>(got);
        // Until its receipt the helper sends only marks (four zero bytes).
        while (takePostHelperAliveMark(nativeReadyBytes, nativeReadyFilled))
            audio.alive.mark(now);
        if (nativeReadyFilled == 0 || nativeReadyBytes[0] == 0) return NativeReadyState::pending;
        if (! receiptStarted) nativeReadyFrameDeadline = now + std::chrono::milliseconds(250);
        const auto completedAt = std::chrono::steady_clock::now();
        if (completedAt >= nativeReadyFrameDeadline)
            return timedOutNative("native-ready-late");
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
        nativeArmDeadline = completedAt + std::chrono::seconds(30);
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
                            PostHelperRefCommands::CaptureAdmission permission,
                            std::uint32_t hostRateHz = 0, std::uint64_t hostFormatGeneration = 0) noexcept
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
                                         agreed.layout, agreed.maximumAgeNs, true};
        // The helper taps at the app's output device rate. A DAW at another
        // supported rate gets the same blocks converted on this worker; the
        // receiver is armed at the DAW rate so the render does not drop them.
        // A DAW rate the converter cannot reach is named, not waited on.
        auto armedFormat = format;
        rate.release();
        if (format.rateHz && hostRateHz && hostRateHz != format.rateHz)
        {
            if (! PostAppRateConverter::supportedRate(hostRateHz))
            {
                failure = Event::unsupportedHostRate;
                return false;
            }
            if (! rate.configure(format.rateHz, hostRateHz, format.layout == kirin::app_compare::wire::Layout::mono ? 1 : 2))
                return false;
            armedFormat.rateHz = hostRateHz;
        }
        if (! format.rateHz || ! route.armQuiescent(armedFormat, epoch, true, hostFormatGeneration))
            return false;
        approvedIngress.emplace(format);
        armedHostRate = hostRateHz;
        armedHostGeneration = hostFormatGeneration;
        return true;
    }

    // Once the same lifetime has a separately selected source, OS consent,
    // and an armed private receiver, the existing pump may handle one turn.
    PostHelperMacAudioPump::Result readAudio(RefOutput& route,
                                            PostHelperRefCommands::CaptureAdmission permission,
                                            PostHelperAudioFormatOffer expected,
                                            std::uint64_t maximumAgeNs,
                                            std::uint32_t hostRateHz = 0,
                                            std::uint64_t hostFormatGeneration = 0) noexcept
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
        // Any DAW re-prepare after the arm (even back to the same rate) ends
        // this audition with its own reason; the converter is not reused.
        if (hostRateHz != armedHostRate || hostFormatGeneration != armedHostGeneration)
        {
            failure = Event::hostRateChanged;
            retire(route);
            return Result::retired;
        }
        if (! stillMatchesPostHelperAudioFormat(*approvedIngress, epoch, expected, maximumAgeNs)
            || ! verifyPostHelperMacSource(channel, epoch, selectedSource))
        {
            retire(route);
            return Result::retired;
        }
        const auto result = audio.service(channel, epoch, route, *approvedIngress, permission,
                                          rate.converting() ? &rate : nullptr);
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
        pickerForegroundLifetime.reset();
        if (route.armedForIngress(epoch))
            route.stop();
        (void) requestVerifiedPostHelperClose(channel, epoch);
        closePostHelperMacChannel(channel);
        selectedSource = {};
        approvedIngress.reset();
        rate.release();
        armedHostRate = 0; armedHostGeneration = 0;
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
    std::shared_ptr<const bool> pickerForegroundLifetime;
    #include "PostHelperMacWorkerPrivate.h"
    NativeReadyState unavailable(Event event) noexcept
    {
        failure = event;
        return NativeReadyState::unavailable;
    }
    Event failure = Event::captureUnavailable;
    NativeReceipt nativeReadyBytes {};
    std::size_t nativeReadyFilled = 0;
    std::chrono::steady_clock::time_point nativeArmDeadline {}, nativeReadyFrameDeadline {};
    std::optional<PostHelperNativeReady> nativeReadyReceipt;
    const std::uint64_t epoch;
    PostHelperMacLaunch channel;
    PostHelperMacAudioPump audio;
    PostHelperSelection selectedSource {};
    PostAppSnapshot::DisplayName selectedName {};
    std::int64_t selectedDisplayPid = 0;
    std::optional<RefOutput::Format> approvedIngress;
    PostAppRateConverter rate;
    std::uint32_t armedHostRate = 0;
    std::uint64_t armedHostGeneration = 0;
    PostHelperAReturnWitness aReturn;
    State state_ = State::unavailable;
    bool chooserPublished = false, quiescencePublished = false;
};
}
#endif
