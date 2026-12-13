#pragma once

#include <cstdint>

namespace hypha::app_compare
{
// Product control side only. The owner verifies the helper bundle, authenticates
// the private connection and proves session/audio ownership before issuing events.
// These decisions never inspect permissions, start a tap or touch audio buffers.
class PostHelperLifecycle final
{
public:
    enum class Phase { idle, starting, choosing, ready, preparing, armed, listening, retiring };
    enum class Event { startVerified, helloVerified, sourceChosen, startChosen,
                       audioReady, outputObserved, returnRequested, stop, permissionDenied, captureUnavailable, sourceClosed, helperClosed, protectedSource, launchFailed,
                       timedOut, ownerLost, matchLimited, noSignal, quiescent };
    enum class Reason { none, returned, stopped, permission, captureUnavailable, closed, helperExited, protectedAudio, startFailure, deadline, owner, level, noSignal };
    enum Action : unsigned { noAction = 0, launch = 1, choose = 2, prepare = 4,
                             allowE = 8, restoreA = 16, retire = 32 };
    struct Outcome
    {
        Phase phase;
        unsigned actions;
        Reason reason;
    };

    constexpr Outcome apply(std::uint64_t epoch, Event event) noexcept
    {
        if (event == Event::startVerified)
        {
            // Require a new lifetime; never reopen using a delayed callback.
            if (phase != Phase::idle || epoch == 0 || epoch <= lastEpoch)
                return unchanged();
            lastEpoch = epoch;
            lastReason = Reason::none;
        }
        else if (lastEpoch == 0 || epoch != lastEpoch)
            return unchanged();

        if (phase == Phase::idle || phase == Phase::retiring)
        {
            if (event != Event::quiescent && event != Event::startVerified)
                return unchanged();
        }
        else
        {
            switch (event)
            {
                case Event::returnRequested:  return finish(Reason::returned);
                case Event::stop:             return finish(Reason::stopped);
                case Event::permissionDenied: return finish(Reason::permission);
                case Event::captureUnavailable: return finish(Reason::captureUnavailable);
                case Event::sourceClosed:      return finish(Reason::closed);
                case Event::helperClosed:      return finish(Reason::helperExited);
                case Event::protectedSource:  return finish(Reason::protectedAudio);
                case Event::launchFailed:      return finish(Reason::startFailure);
                case Event::timedOut:          return finish(Reason::deadline);
                case Event::ownerLost:         return finish(Reason::owner);
                case Event::matchLimited:      return finish(Reason::level);
                case Event::noSignal:          return finish(Reason::noSignal);
                default: break;
            }
        }

        for (auto row : transitions)
        {
            if (row.from != phase || row.event != event)
                continue;
            phase = row.to;
            return {phase, row.actions, lastReason};
        }
        return unchanged();
    }

private:
    struct Transition { Phase from; Event event; Phase to; unsigned actions; };
    static constexpr Transition transitions[] {
        {Phase::idle, Event::startVerified, Phase::starting, launch},
        {Phase::starting, Event::helloVerified, Phase::choosing, choose},
        {Phase::choosing, Event::sourceChosen, Phase::ready, noAction},
        {Phase::ready, Event::startChosen, Phase::preparing, prepare},
        {Phase::preparing, Event::audioReady, Phase::armed, allowE},
        {Phase::armed, Event::outputObserved, Phase::listening, noAction},
        {Phase::retiring, Event::quiescent, Phase::idle, noAction}
    };
    Phase phase = Phase::idle;
    std::uint64_t lastEpoch = 0;
    Reason lastReason = Reason::none;

    constexpr Outcome unchanged() const noexcept { return {phase, noAction, lastReason}; }
    constexpr Outcome finish(Reason reason) noexcept
    {
        phase = Phase::retiring;
        lastReason = reason;
        // Owner must consume restoreA before requesting helper retirement; only
        // quiescent (producer stopped, callback fenced) admits a fresh launch.
        return {phase, restoreA | retire, reason};
    }
};
}
