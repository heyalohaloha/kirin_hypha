#pragma once

#include "PostHelperAudioFraming.h"
#include "PostHelperAudioLease.h"
#include "PostHelperAliveWatch.h"
#include "PostHelperDeadlineNote.h"
#include "PostHelperMacLaunch.h"

#if defined(__APPLE__)
#include <cerrno>
#include <chrono>
#include <cstdio>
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
    // Sound that only ever arrives too old to play ends the session too.
    static constexpr auto lateLimit = std::chrono::seconds (5);
    PostHelperAliveWatch alive; // the whole private session, across epochs of one helper

    PostHelperLifecycle::Event ending() const noexcept { return failure; }

    Result service(const PostHelperMacLaunch& channel, std::uint64_t currentEpoch,
                   RefOutput& route, const RefOutput::Format& admitted,
                   PostHelperRefCommands::CaptureAdmission permission,
                   PostAppRateConverter* rate = nullptr) noexcept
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
            // Read before judging the peer: when this worker itself was held up,
            // the sound is already waiting here. Its own capture time decides.
            const auto count = ::recv(channel.fd, framing.writeAt(), framing.remaining(), MSG_DONTWAIT);
            const auto readError = count < 0 ? errno : 0;
            const auto now = Clock::now();
            // A quiet app sends nothing and is waited for. A lost child, source
            // or output still ends below or in the owning session.
            if (readError == EINTR) continue;
            if (readError == EAGAIN || readError == EWOULDBLOCK)
                return framing.expired(frameStart, now) || alive.expired(now)
                    ? retire(route, currentEpoch, PostHelperLifecycle::Event::timedOut,
                        framing.expired(frameStart, now) ? "audio-partial" : "audio-helper-heartbeat") : Result::active;
            if (count == 0) return retire(route, currentEpoch, PostHelperLifecycle::Event::helperClosed);
            if (count < 0) return retire(route, currentEpoch);
            if (! framing.pending())
                frameStart = now;
            const auto stage = framing.commit(static_cast<std::size_t>(count));
            if (stage == PostHelperAudioFraming::Read::alive || stage == PostHelperAudioFraming::Read::complete)
                alive.mark(now);
            if (stage == PostHelperAudioFraming::Read::invalid)
                return retire(route, currentEpoch);
            if (stage == PostHelperAudioFraming::Read::complete)
            {
                const auto complete = Clock::now();
                const auto ingress = forwardVerifiedPostHelperMacAudio(channel, currentEpoch, route,
                    admitted, permission, framing.packet(), framing.size(), ::clock_gettime_nsec_np(CLOCK_UPTIME_RAW),
                    rate);
                framing.clear();
                if (ingress == PostHelperAudioResult::late)
                {
                    // Catching up after a stall is waited for, but not without end.
                    // Late sound spaced out by a second or so is still the same failure.
                    if (lateSince == Clock::time_point {} || complete - lateLast >= lateLimit)
                        lateSince = complete;
                    lateLast = complete;
                    if (complete - lateSince >= lateLimit)
                        return retire(route, currentEpoch, PostHelperLifecycle::Event::timedOut, "audio-late-series");
                    continue;
                }
                lateSince = {};
                if (ingress != PostHelperAudioResult::forwarded
                    || ! liveness.forwarded(currentEpoch, complete))
                    return route.frameExpired()
                        ? retire(route, currentEpoch, PostHelperLifecycle::Event::timedOut, "audio-frame-expired")
                        : retire(route, currentEpoch);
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
    PostHelperAudioFraming framing;
    PostHelperAudioLease liveness;
    std::uint64_t epoch = 0;
    std::chrono::steady_clock::time_point frameStart {}, lateSince {}, lateLast {};

    PostHelperLifecycle::Event failure = PostHelperLifecycle::Event::ownerLost;
    Result retire(RefOutput& route, std::uint64_t ownedEpoch,
                  PostHelperLifecycle::Event event = PostHelperLifecycle::Event::ownerLost,
                  const char* stage = nullptr) noexcept // named only for a terminal deadline, on the worker
    {
        if (stage != nullptr) noteAppDeadline(stage);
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
