#pragma once
#include "HyphaWatchWindows.h"
#include <memory>
#include <optional>

namespace hypha::ui_preferences { struct WatchPermissionStamp; }

namespace hypha::watch
{
// Internal view-only request control, invoked from one editor message thread. No processor,
// host, optional analyser, file, or wire manipulation is available to this policy.
enum class RequestAck : std::uint8_t
{ applied = 0, unsupported = 4, off = 5, recordBusy = 6, listen = 7, blind = 8, offline = 9,
  restore = 10, user = 11, closed = 12, invalid = 13 };

struct RequestGuards
{
    bool recordBusy = false, listen = false, blind = false, offline = false, restore = false,
         local = false, showing = true;
};
constexpr std::optional<RequestAck> refuseViewRequest (RequestGuards facts) noexcept
{
    if (facts.recordBusy) return RequestAck::recordBusy;
    if (facts.listen) return RequestAck::listen;
    if (facts.blind) return RequestAck::blind;
    if (facts.offline) return RequestAck::offline;
    if (facts.restore) return RequestAck::restore;
    if (facts.local) return RequestAck::user;
    if (!facts.showing) return RequestAck::closed;
    return {};
}

// Only these two real view bodies have a known display-only path. No request may invoke
// a local audition action or implicitly choose PRE/POST, a plugin, or another analyser.
constexpr bool simpleView (const ViewCodes& value) noexcept
{
    return value[2] == 1 && ((value[0] == 1 && value[1] == 1 && value[3] == 0)
         || (value[0] == 2 && value[1] == 3 && value[3] >= 1 && value[3] <= 5));
}
inline std::optional<ViewCodes> resolveTransientView (const ViewCodes& current,
                                                     const ViewCodes& request) noexcept
{
    if (! simpleView (current)) return {};
    auto next = current;
    for (std::size_t i = 0; i < next.size(); ++i)
        if (request[i] != 0) next[i] = request[i];
    if (next[0] != 2 && request[0] != 0 && request[3] == 0) next[3] = 0;
    return simpleView (next) ? std::optional<ViewCodes> { next } : std::nullopt;
}

template<class Read> bool sameRenderedView (const ViewCodes& expected, Read read) noexcept
{ return simpleView (expected) && read() == expected; }

struct CurrentViewAck
{
    std::uint64_t window, ticket, authority, engine, local;
    ViewCodes view;
    std::shared_ptr<const ui_preferences::WatchPermissionStamp> permission {};

    bool stillCurrent (const CurrentViewAck& now) const noexcept
    {
        return window != 0 && ticket != 0 && engine != 0 && window == now.window
            && authority == now.authority && engine == now.engine && local == now.local
            && view == now.view;
    }
};

struct CurrentViewAckRetry
{
    void remember (CurrentViewAck snapshot, CurrentAck outcome)
    { next = outcome == CurrentAck::contended ? std::optional<CurrentViewAck> (snapshot) : std::nullopt; }

    std::optional<CurrentViewAck> consume()
    {
        auto once = next;
        next.reset();
        return once;
    }

private:
    std::optional<CurrentViewAck> next;
};

struct TransientView
{
    std::optional<ViewCodes> base;
    CurrentViewAckRetry currentAckRetry;
    std::uint8_t baseRange = 0;
    std::uint64_t authority = 0, engineGeneration = 0, localSerial = 0;
    std::uint32_t lastLocal = 0, restoreAt = 0;
    bool localSeen = false, restoreSeen = false, ownsLocalTime = false;
    std::optional<double> localUptime, restoreUptime;

    static bool recentUptime (double now, double event) noexcept
    { return now >= event && now - event < 1000.0; }

    static bool recent (std::uint32_t now, std::uint32_t event) noexcept
    { return now - event < 1000u; } // unsigned 32-bit monotonic rollover is defined.
};
}
