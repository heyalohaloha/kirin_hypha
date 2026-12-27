#pragma once

#include "PostHelperRefControl.h"
#include "WinAppCaptureTerminal.h"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace hypha::app_compare
{
// What a quiet app or a stopped DAW may and may not end while APP waits. Pure
// control-side decisions shared by both owners; no OS calls and no audio.

// Mac: a DAW that stops calling is not a failure of a comparison that was never
// heard. Once APP was audible, a resumed callback must not select it again.
constexpr bool macHostSilenceEndsComparison (bool hostLive, bool heard) noexcept
{ return ! hostLive && heard; }

// Mac: the helper says it is ready only with the first captured block, so a quiet
// app sends nothing yet. Only a frame that started arriving, or a received
// receipt that could not be armed, has a deadline.
template <class Time>
constexpr bool macNativeStartExpired (bool received, bool armed, std::size_t filled,
                                      Time now, Time frameDeadline, Time armDeadline) noexcept
{
    if (received) return ! armed && now >= armDeadline;
    return filled != 0 && now >= frameDeadline;
}

// Windows: only the reader's own timeout, on a stream that had started, keeps the
// choice. A closed app, an invalidated output and a refusal end as before.
constexpr bool winTimeoutKeepsChoice (WinCaptureEnd end, bool wasReading, bool twoMix) noexcept
{ return end == WinCaptureEnd::timeout && wasReading && twoMix; }

// While the choice is kept the view never asks to choose again.
constexpr void winShowKeptChoice (PostAppSnapshot& view) noexcept
{
    view.reason = PostHelperLifecycle::Reason::none;
    if (view.phase == PostAppSnapshot::Phase::unavailable) view.phase = PostAppSnapshot::Phase::opening;
}

// The kept choice, read once after the old capture is gone. It belongs to one DAW
// preparation and one selection, and only to a comparison that was never heard.
// Message thread only.
template <class Source>
class PostAppResumeChoice
{
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto spacing = std::chrono::seconds (1); // never a tight reopen loop

    struct Binding { std::uint64_t hostFormat {}, selection {}; };

    void keep (const Source& chosen, Binding made, bool heard, Clock::time_point now)
    {
        if (heard) return forget(); // APP was audible: it is never selected again by itself
        kept = chosen;
        bound = made;
        last = now; // the first retry waits too
    }
    void forget() noexcept { kept.reset(); }
    bool pending() const noexcept { return kept.has_value(); }
    std::optional<Source> take (Clock::time_point now, Binding current)
    {
        if (kept && (current.hostFormat != bound.hostFormat || current.selection != bound.selection)) forget();
        if (! kept || now < last + spacing) return {};
        last = now;
        return std::exchange (kept, std::nullopt);
    }

private:
    std::optional<Source> kept;
    Binding bound {};
    Clock::time_point last {};
};
}
