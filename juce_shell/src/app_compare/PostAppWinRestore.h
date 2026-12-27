#pragma once

#if defined (_WIN32)
#include <chrono>
#include "../HyphaThreadName.h"
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace hypha::app_compare
{
// Called from a private MTA worker only. Does nothing while another POST
// instance owns the adjustment or when its identity cannot be confirmed.
void recoverWinAppVolume() noexcept;
// True when Hypha cannot tell which level to give back: the user has to.
bool winVolumeNeedsHand() noexcept;
void winVolumeChoiceStarted() noexcept;

// One per process while a POST exists. An app that quit while Hypha had it
// lowered starts again at that level: give its own level back within 3 s, even
// when APP is never opened again. It only looks for a file when nothing is owed.
class WinAppVolumeKeeper
{
public:
    static std::shared_ptr<WinAppVolumeKeeper> shared() noexcept
    {
        try
        {
            static std::mutex lock;
            static std::weak_ptr<WinAppVolumeKeeper> only;
            const std::lock_guard<std::mutex> hold (lock);
            auto current = only.lock();
            if (! current) only = current = std::make_shared<WinAppVolumeKeeper>();
            return current;
        }
        catch (...) { return {}; } // the next choice of an app still recovers
    }
    WinAppVolumeKeeper() : worker ([this] { run(); }) {}
    ~WinAppVolumeKeeper()
    {
        { const std::lock_guard<std::mutex> hold (mutex); closing = true; }
        wake.notify_all();
        worker.join();
    }
private:
    void run()
    { ::hypha::nameThisThread ("hypha-app-keep");
        std::unique_lock<std::mutex> hold (mutex);
        while (! wake.wait_for (hold, std::chrono::seconds (3), [this] { return closing; }))
        {
            hold.unlock();
            recoverWinAppVolume();
            hold.lock();
        }
    }
    std::mutex mutex;
    std::condition_variable wake;
    bool closing = false;
    std::thread worker; // last: starts after the members that it uses
};
}
#endif
