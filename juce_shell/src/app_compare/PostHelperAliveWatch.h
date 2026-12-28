#pragma once
#include <chrono>

namespace hypha::app_compare
{
// Whether the helper process itself is still turning. Waiting for a quiet app has
// no limit; a helper that stops sending its marks does. The helper sends four zero
// bytes between frames every 250 ms (HelperProductAudioSender.h). Worker only.
class PostHelperAliveWatch final
{
public:
    using Time = std::chrono::steady_clock::time_point;
    static constexpr auto firstLimit = std::chrono::seconds (60); // the OS may be asking for permission
    static constexpr auto gapLimit = std::chrono::seconds (2);
    void start (Time now) noexcept { if (! started) { started = true; last = now; } }
    void mark (Time now) noexcept { started = seen = true; last = now; }
    // Judge only after reading what is already waiting: a held-up worker is not a hung helper.
    bool expired (Time now) const noexcept
    { return started && now - last >= (seen ? std::chrono::seconds (gapLimit) : std::chrono::seconds (firstLimit)); }

private:
    Time last {};
    bool started = false, seen = false;
};
}
