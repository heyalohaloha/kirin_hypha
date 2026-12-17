#pragma once

#include "PostHelperLifecycle.h"
#include <array>
#include <cstdint>

namespace hypha::app_compare
{
// An editor request is not a persisted setting, a transport command, or
// evidence that audio has switched. See processor ownership of the lifecycle.
enum class PostAppAction { choose, start, change, returnToA, stop, listenA, listenApp };
enum class PostAppRequestResult { unavailable, busy, accepted };

struct PostAppSnapshot
{
    enum class Phase { hidden, idle, opening, choosing, ready,
                       matching, listening, recovering, unavailable };
    Phase phase = Phase::hidden;
    PostHelperLifecycle::Reason reason = PostHelperLifecycle::Reason::none;
    std::uint64_t generation = 0;
    bool aOutputConfirmed = false;
    using DisplayName = std::array<char, 192>;
    DisplayName selectedName {}; // UTF-8, display only, lifetime of this choice
    bool hearingApp = false;
    std::uint8_t matchPercent = 0;
    std::int64_t selectedPid = 0;
    bool hostLive = false, dawSignal = false, appSignal = false;
    bool twoMix = true, matchPaused = false;
    bool awaitingAOutput = false; // a display hint, never affirmative output evidence
    float matchShortfallDb = 0.f; // only the published, same-generation match
    float peakShortfallDb = 0.f; // recently heard APP, same selection and generation
    enum class DirectVolume { none, handedOff, confirmed };
    DirectVolume directVolume = DirectVolume::none; // Windows only, selection-local display evidence
    bool monitorLimited = false; // applies only to the current observed APP output
    std::uint8_t dawTicks = 0, appTicks = 0; // accepted 100 ms windows, not present input flags
    float initialAppGainDb = 0.f; // base gain, before live output protection
    bool initialAppGainKnown = false;
};

constexpr PostAppSnapshot::Phase presentPostAppPhase(PostHelperLifecycle::Phase phase,
                                                     PostHelperLifecycle::Reason reason) noexcept
{
    using Control = PostHelperLifecycle;
    using Phase = PostAppSnapshot::Phase;
    switch (phase)
    {
        case Control::Phase::idle:
            return reason == Control::Reason::none || reason == Control::Reason::returned
                || reason == Control::Reason::stopped ? Phase::idle : Phase::unavailable;
        case Control::Phase::starting: return Phase::opening;
        case Control::Phase::choosing: return Phase::choosing;
        case Control::Phase::ready: return Phase::ready;
        case Control::Phase::preparing:
        case Control::Phase::armed: return Phase::matching;
        case Control::Phase::listening: return Phase::listening;
        case Control::Phase::retiring: return Phase::recovering;
    }
    return Phase::unavailable;
}
}
