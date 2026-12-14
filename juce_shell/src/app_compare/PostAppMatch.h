#pragma once

#include "AppCompareRefMeasurement.h"
#include "AppCompareRefOutput.h"
#include <chrono>

namespace hypha::app_compare
{
// Serialized on the product worker, never constructed or run on the audio thread.
// Measure once per explicit Start. No unity fallback and no gain on ordinary A.
class PostAppMatch final
{
public:
    using Clock = std::chrono::steady_clock;
    enum class Result { pending, matched, insufficientHeadroom, noSignal, expired, failed };

    explicit PostAppMatch(std::uint64_t generation, Clock::time_point now)
        : epoch(generation), deadline(now + std::chrono::seconds(30))
    {
        a.reset(epoch);
        e.reset(epoch);
    }

    Result service(RefOutput& route, Clock::time_point now)
    {
        auto* queue = route.matchInput(epoch);
        if (! queue) return Result::failed;
        // A DAW request before publication invalidates the entire pending window.
        // Never measure a stale pair or carry a deadline across that interruption.
        if (route.mustRestartMatch())
        {
            if (! route.discardInterruptedPairs()) return Result::pending;
            a.reset(epoch);
            e.reset(epoch);
            plan = {};
            frames = 0;
            result = Result::pending;
            published = false;
            paused = true;
        }
        if (! route.wantsApp() && ! published)
        {
            paused = true;
            return Result::pending;
        }
        if (paused)
        {
            deadline = now + std::chrono::seconds(30);
            paused = false;
        }
        if (result == Result::pending && now >= deadline)
            return Result::expired;
        queue->consume([this](const PostAppMatchQueue::Block& block) {
            if (result != Result::pending) return;
            if (! a.push(block.a.data(), block.frames, block.rate, block.channels, epoch)
                || ! e.push(block.e.data(), block.frames, block.rate, block.channels, epoch))
            {
                result = Result::failed;
                return;
            }
            frames += block.frames;
            if (frames < (block.rate / 10) * static_cast<int>(matchWindowTicks)) return;
            plan = planMatch(a.facts(), e.facts(), epoch);
            result = admissiblePlan(plan, epoch) ? Result::matched
                : plan.status == MatchStatus::insufficientHeadroom ? Result::insufficientHeadroom
                                                                 : Result::noSignal;
        });
        if (queue->overflow() || ! route.productFrameAccepted(epoch)) return Result::failed;
        if (route.mustRestartMatch()) return Result::pending;
        if (result == Result::matched && ! published)
        {
            route.publishMatch(plan);
            published = true;
        }
        return result;
    }

private:
    const std::uint64_t epoch;
    Clock::time_point deadline;
    RefMeasurement a, e;
    MatchPlan plan {};
    int frames = 0;
    Result result = Result::pending;
    bool published = false, paused = false;
};
}
