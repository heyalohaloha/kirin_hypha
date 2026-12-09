#pragma once

#include "PostHelperMacAudioPump.h"

#if defined(__APPLE__)
#include <cassert>

namespace hypha::app_compare
{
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

    // Once the same lifetime has a separately selected source, OS consent,
    // and an armed private receiver, the existing pump may handle one turn.
    PostHelperMacAudioPump::Result readAudio(RefOutput& route,
                                            const RefOutput::Format& admitted,
                                            PostHelperRefCommands::CaptureAdmission permission) noexcept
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
        if (! route.armedForIngress(epoch))
            return Result::inactive;
        const auto result = audio.service(channel, epoch, route, admitted, permission);
        if (result == Result::retired)
            retire(route);
        return result;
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
        state_ = State::retiring;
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
    const std::uint64_t epoch;
    PostHelperMacLaunch channel;
    PostHelperMacAudioPump audio;
    State state_ = State::unavailable;
};
}
#endif
