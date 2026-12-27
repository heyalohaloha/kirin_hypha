#pragma once
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace hypha::tests
{
// Fixture workers publish after a processing block, never from inside a
// product audio callback. Status remains the caller's existing predicate.
class FixtureAudioProgress
{
public:
    void changed()
    {
        // Cross the same mutex as the waiter after changing predicate state.
        // This closes the gap between its last load and entering a wait.
        { const std::lock_guard<std::mutex> publish (mutex); }
        changedEvent.notify_all();
    }

    template <typename Predicate>
    bool waitUntil (std::chrono::steady_clock::time_point deadline, Predicate&& ready)
    {
        std::unique_lock<std::mutex> guard (mutex);
        return changedEvent.wait_until (guard, deadline, ready);
    }

    template <typename Predicate>
    void wait (Predicate&& ready)
    {
        std::unique_lock<std::mutex> guard (mutex);
        changedEvent.wait (guard, ready);
    }
private:
    std::mutex mutex;
    std::condition_variable changedEvent;
};
}
