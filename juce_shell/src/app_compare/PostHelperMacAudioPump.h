#pragma once

#include "PostHelperAudioFraming.h"
#include "PostHelperAudioLease.h"
#include "PostHelperMacLaunch.h"

#if defined(__APPLE__)
#include <cerrno>
#include <chrono>
#include <sys/socket.h>
#include <time.h>

namespace hypha::app_compare
{
// On one product worker only; no thread, endpoint creation, filesystem,
// audio-device access or control commands. Never call from RT or the editor.
class PostHelperMacAudioPump final
{
public:
    enum class Result { inactive, active, retired };

    PostHelperLifecycle::Event ending() const noexcept { return failure; }

    Result service(const PostHelperMacLaunch& channel, std::uint64_t currentEpoch,
                   RefOutput& route, const RefOutput::Format& admitted,
                   PostHelperRefCommands::CaptureAdmission permission) noexcept
    {
        using Clock = std::chrono::steady_clock;
        if (! channel.controlAuthenticated(currentEpoch))
        {
            if (epoch != 0 && epoch == currentEpoch)
                return retire(route, epoch);
            return Result::inactive; // a delayed request cannot clear a newer worker
        }
        if (! route.armedForIngress(currentEpoch))
        {
            if (epoch == currentEpoch)
            {
                framing.clear();
                liveness.end(epoch);
                epoch = 0;
            }
            return Result::inactive;
        }

        if (permission != PostHelperRefCommands::CaptureAdmission::userPermitted)
            return retire(route, currentEpoch);

        if (currentEpoch != epoch)
        {
            framing.clear();
            liveness.end(epoch);
            if (! liveness.start(currentEpoch, Clock::now()))
                return Result::inactive;
            epoch = currentEpoch;
        }

        // Up to twelve nonblocking socket reads per scheduling turn. The
        // transport is only the authenticated inherited socket; no reconnect.
        for (int turn = 0; turn < 12; ++turn)
        {
            const auto now = Clock::now();
            if (! liveness.isLive(currentEpoch, now)
                || (framing.pending() && now >= frameDeadline))
                return retire(route, currentEpoch, PostHelperLifecycle::Event::timedOut);
            const auto count = ::recv(channel.fd, framing.writeAt(), framing.remaining(), MSG_DONTWAIT);
            if (count < 0 && errno == EINTR) continue;
            if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return Result::active;
            if (count == 0) return retire(route, currentEpoch, PostHelperLifecycle::Event::helperClosed);
            if (count < 0) return retire(route, currentEpoch);
            if (! framing.pending())
                frameDeadline = now + frameTimeout;
            const auto stage = framing.commit(static_cast<std::size_t>(count));
            if (stage == PostHelperAudioFraming::Read::invalid)
                return retire(route, currentEpoch);
            if (stage == PostHelperAudioFraming::Read::complete)
            {
                const auto complete = Clock::now();
                if (complete >= frameDeadline || ! liveness.isLive(currentEpoch, complete))
                    return retire(route, currentEpoch, PostHelperLifecycle::Event::timedOut);
                const auto ingress = forwardVerifiedPostHelperMacAudio(channel, currentEpoch, route,
                    admitted, permission, framing.packet(), framing.size(), ::clock_gettime_nsec_np(CLOCK_UPTIME_RAW));
                framing.clear();
                if (ingress != PostHelperAudioResult::forwarded
                    || ! liveness.forwarded(currentEpoch, complete))
                    return retire(route, currentEpoch, route.frameExpired()
                        ? PostHelperLifecycle::Event::timedOut : PostHelperLifecycle::Event::ownerLost);
            }
        }
        return Result::active;
    }

    // Control-side witness only: no expiry refresh and no permission claim.
    bool currentLeaseIsLive(std::uint64_t generation) const noexcept
    {
        return generation == epoch
            && liveness.isLive(generation, PostHelperAudioLease::Clock::now());
    }

private:
    static constexpr auto frameTimeout = std::chrono::milliseconds(250);
    PostHelperAudioFraming framing;
    PostHelperAudioLease liveness;
    std::uint64_t epoch = 0;
    std::chrono::steady_clock::time_point frameDeadline {};

    PostHelperLifecycle::Event failure = PostHelperLifecycle::Event::ownerLost;
    Result retire(RefOutput& route, std::uint64_t ownedEpoch,
                  PostHelperLifecycle::Event event = PostHelperLifecycle::Event::ownerLost) noexcept
    {
        failure = event;
        framing.clear();
        liveness.end(ownedEpoch);
        epoch = 0;
        if (route.armedForIngress(ownedEpoch))
            route.stop();
        return Result::retired;
    }
};
}
#endif
