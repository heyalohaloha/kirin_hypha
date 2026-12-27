#pragma once
#include <condition_variable>
#include <mutex>

namespace hypha::app_compare
{
// Only for a verified, quiescent APP owner. Both callers are non-RT.
// This mailbox wake does not admit an action or observe any audio.
constexpr bool postHelperMayWaitIdle (bool ownerCurrent, bool closing, bool hasChild, bool idle, bool awaitingA) noexcept
{
    return ownerCurrent && ! closing && ! hasChild && idle && ! awaitingA;
}

class PostHelperFirstCommandWait final
{
public:
    void accepted() noexcept
    {
        { const std::lock_guard<std::mutex> lock(gate); pending = true; }
        changed.notify_one();
    }

    // A display-only host-live change should refresh even after a trial ends.
    void hostStateChanged() noexcept { accepted(); }

    void close() noexcept
    {
        { const std::lock_guard<std::mutex> lock(gate); closed = true; }
        changed.notify_one();
    }

    bool wait() noexcept
    {
        std::unique_lock<std::mutex> lock(gate);
        changed.wait(lock, [this] { return closed || pending; });
        if (closed)
            return false;
        pending = false;
        return true;
    }

private:
    std::mutex gate;
    std::condition_variable changed;
    bool closed = false, pending = false;
};
}
