#include "HeldFormatTimerResources.h"
#include "local_blind/CountedPublicationSlot.h"

#include <cassert>
#include <condition_variable>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace
{
struct Engine { int rate; int oldClosedRecord; int pair; };
using hypha::held_format::DetachedEngine;

void lateRetirementAllowsNewCallback()
{
    std::mutex fence, control;
    std::condition_variable ready;
    bool retiring = false, allowDestroy = false;
    int destroyed = 0;
    bool timerOwnsFence = false; // only touched by the timer thread
    Engine* live = new Engine { 48'000, 31, 2 };
    std::vector<float> scratch (4);

    const auto destroy = [&] (Engine* old) {
        std::unique_lock<std::mutex> state (control);
        assert (! timerOwnsFence);
        assert (old->oldClosedRecord == 31 && old->pair == 2);
        retiring = true;
        ready.notify_all();
        ready.wait (state, [&] { return allowDestroy; });
        delete old;
        ++destroyed;
    };

    std::thread timer ([&] {
        DetachedEngine<Engine, decltype (destroy)> plan (destroy);
        plan.next = new Engine { 96'000, 31, 2 };
        std::vector<float> preparedScratch (8);
        {
            std::lock_guard<std::mutex> callbackFence (fence);
            timerOwnsFence = true;
            scratch.swap (preparedScratch);
            plan.replace (live);
            assert (plan.retired && plan.retired->rate == 48'000 && plan.next == nullptr);
        }
        timerOwnsFence = false;
    });
    {
        std::unique_lock<std::mutex> state (control);
        ready.wait (state, [&] { return retiring; });
        assert (destroyed == 0);
        std::lock_guard<std::mutex> callback (fence);
        assert (live->rate == 96'000 && live->pair == 2 && scratch.size() == 8);
        allowDestroy = true;
        ready.notify_all();
    }
    timer.join();
    assert (destroyed == 1);
    delete live;
}

void staleAndFailedPlanStayDistinct()
{
    unsigned count = 0;
    const auto destroy = [&] (Engine* e) { ++count; delete e; };
    auto* live = new Engine {48'000, 31, 2};
    {
        DetachedEngine<Engine, decltype (destroy)> discarded (destroy);
        discarded.next = new Engine {96'000, 31, 2};
        // Lost generation: never call replace. Live stays unchanged; the
        // unused candidate is only released after leaving the fenced region.
        assert (live->rate == 48'000 && count == 0);
    }
    assert (count == 1 && live->rate == 48'000);
    {
        DetachedEngine<Engine, decltype (destroy)> failed (destroy);
        failed.replace (live); // an accepted null create uses the existing unavailable route
        assert (live == nullptr && count == 1);
    }
    assert (count == 2);
}

void withdrawRingDoesNotCollectUntilAfterFence()
{
    struct Payload { int* count; ~Payload() { ++*count; } };
    int destroyed = 0;
    hypha::local_blind::CountedPublicationSlot<Payload> slot;
    assert (slot.publish (std::unique_ptr<Payload> (new Payload { &destroyed })));
    {
        auto lease = slot.borrowControl();
        assert (lease);
        assert (slot.retire (false));
        assert (! slot.hasPublishedRealtime());
        assert (! slot.collect() && destroyed == 0);
    }
    assert (destroyed == 0); // the last reader does not destroy it either
    assert (slot.collect() && destroyed == 1);
    // The native route still collects an uncontended retirement immediately.
    assert (slot.publish (std::unique_ptr<Payload> (new Payload { &destroyed })));
    assert (slot.retire() && destroyed == 2);
}
} // namespace

int main()
{
    lateRetirementAllowsNewCallback();
    staleAndFailedPlanStayDistinct();
    withdrawRingDoesNotCollectUntilAfterFence();
    std::puts ("late retirement, stale/null staging and deferred mapped disposal passed");
}
