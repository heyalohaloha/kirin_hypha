#pragma once
#include "AppCompareMatch.h"
#include "PostHelperRefControl.h"

namespace hypha::app_compare
{
enum class DawPlaybackView { unknown, stopped, playing };
// Present the current inputs separately from the two accepted past windows.
// Silence after capture must not look like a fresh successful match.
enum class MatchDisplay { notFinished, confirming, current, previousDawMissing,
                          previousAppMissing, previousBothMissing, previousAppUnconfirmed, previousDawSelected };

inline MatchDisplay matchDisplay (const PostAppSnapshot& state) noexcept
{
    if (state.matchPercent != 100) return MatchDisplay::notFinished;
    if (! state.generation || ! state.hostLive || ! state.twoMix
        || showsAppReturnPending (state)
        || (state.phase != PostAppSnapshot::Phase::matching && state.phase != PostAppSnapshot::Phase::listening)
        || state.matchPaused || ! state.initialAppGainKnown
        || state.directVolume != PostAppSnapshot::DirectVolume::none
        || state.originalWindowTicksPerSource != matchWindowTicks)
        return MatchDisplay::confirming;
    if (! state.dawSignal && ! state.appSignal) return MatchDisplay::previousBothMissing;
    if (! state.dawSignal) return MatchDisplay::previousDawMissing;
    if (! state.appSignal) return MatchDisplay::previousAppMissing;
    if (state.appOutputUnconfirmed) return MatchDisplay::previousAppUnconfirmed;
    if (state.phase == PostAppSnapshot::Phase::listening && state.appFrameReceived && ! state.hearingApp)
        return MatchDisplay::previousDawSelected;
    if (! presentsAudibleApp (state) || ! state.appFrameReceived)
        return MatchDisplay::previousAppUnconfirmed;
    return MatchDisplay::current;
}

// Presentation-only facts supplied by the controller for the same selection.
enum class AppProtectionReason { none, peak, loudness };
struct AppProtectionFacts
{
    bool peakLossValid = false;
    AppProtectionReason reason = AppProtectionReason::none;
    std::uint64_t generation = 0, epoch = 0;
};
struct AppProtectionDisplay
{
    const char* levelKey = nullptr;
    const char* reasonKey = nullptr;
    const char* nextKey = nullptr;
    float db = 0.f;
    bool emphasize = false, held = false;
};
// The controller's facts for the snapshot on screen (H764: the producer side joins here).
inline AppProtectionFacts appProtectionFacts (const PostAppSnapshot& s) noexcept
{
    return { s.peakLossValid, s.limitReason == AppLimitReason::peak ? AppProtectionReason::peak
        : s.limitReason == AppLimitReason::loudness ? AppProtectionReason::loudness : AppProtectionReason::none,
        s.generation, s.generation };
}
inline const char* appProtectionReasonKey (AppProtectionReason reason) noexcept
{
    if (reason == AppProtectionReason::peak) return "APP peak ceiling: -1 dBTP";
    if (reason == AppProtectionReason::loudness) return "Listening protection: limited at +10 LU";
    return nullptr;
}
// Local presentation history only. It cannot admit an audio frame, infer a
// producer quantity, or retain a previous selection's result as a current one.
class AppProtectionHistory
{
public:
    AppProtectionDisplay observe (const PostAppSnapshot& state, DawPlaybackView transport,
                                  AppProtectionFacts facts, double nowMs) noexcept
    {
        if (! facts.peakLossValid || facts.epoch == 0 || facts.generation != state.generation
            || ! std::isfinite (nowMs) || nowMs < 0.0 || transport == DawPlaybackView::stopped
            || state.selectedPid <= 1 || matchDisplay (state) != MatchDisplay::current
            || state.replacementFailure != PostHelperLifecycle::Reason::none
            || ! std::isfinite (state.peakShortfallDb) || state.peakShortfallDb < 0.f)
        {
            *this = {};
            return {};
        }
        if (generation != facts.generation || epoch != facts.epoch || pid != state.selectedPid
            || nowMs < lastMs)
        {
            *this = {};
            generation = facts.generation; epoch = facts.epoch; pid = state.selectedPid;
        }
        lastMs = nowMs;
        const auto reason = appProtectionReasonKey (facts.reason);
        const auto db = state.peakShortfallDb;
        if (db > 0.5f)
        {
            belowSinceMs = -1.0;
            retained = { "Loud parts reduced by %1 dB", reason,
                db > 3.f ? "Lower the app volume, then match levels again." : nullptr, db, true, false };
            return retained;
        }
        if (retained.levelKey)
        {
            if (belowSinceMs < 0.0) belowSinceMs = nowMs;
            if (nowMs - belowSinceMs < 3000.0)
            {
                auto held = retained;
                held.levelKey = "Previous peak reduction: %1 dB";
                held.reasonKey = nullptr; // not a claim about the present reason
                held.held = true;
                return held;
            }
            retained = {};
        }
        // A valid loudness-protection reason is not a measured peak loss.
        if (facts.reason == AppProtectionReason::loudness)
            return { "Listening protection: limited at +10 LU", nullptr, nullptr, 0.f, false, false };
        return {};
    }
private:
    std::uint64_t generation = 0, epoch = 0;
    std::int64_t pid = 0;
    double belowSinceMs = -1.0, lastMs = -1.0;
    AppProtectionDisplay retained {};
};

inline bool appProtectionActionNeedsOwnLine (const AppProtectionDisplay& protection,
                                                int availableHeight, int requiredHeight) noexcept
{
    return protection.nextKey != nullptr && availableHeight < requiredHeight;
}

// The accepted initial shortage is a historical match fact, not current PCM.
inline bool hasAcceptedInitialShortfall (const PostAppSnapshot& state) noexcept
{
    return state.generation != 0 && state.selectedPid > 1 && state.twoMix
        && state.phase != PostAppSnapshot::Phase::idle && state.phase != PostAppSnapshot::Phase::hidden
        && state.matchPercent == 100 && state.initialAppGainKnown
        && state.originalWindowTicksPerSource == matchWindowTicks
        && std::isfinite (state.matchShortfallDb) && state.matchShortfallDb > 0.5f;
}

inline const char* appMatchCompletionKey (const PostAppSnapshot& state, DawPlaybackView transport,
                                          const char* completed) noexcept
{
    return transport == DawPlaybackView::stopped && state.matchPercent == 100
        && state.initialAppGainKnown && state.originalWindowTicksPerSource == matchWindowTicks
        ? "Last match: DAW stopped" : completed;
}

// UI only: a stand-alone return token may outlive the usual phase view.
constexpr const char* activeReturnDisplayKey (const PostAppSnapshot& state, DawPlaybackView transport) noexcept
{
    using Phase = PostAppSnapshot::Phase;
    if (state.localDawOutputPending || (state.pendingReturnEpoch != 0
        && (state.phase == Phase::ready || state.phase == Phase::matching || state.phase == Phase::listening)))
    {
        // A missing callback is not evidence that DAW playback stopped.
        if (transport == DawPlaybackView::stopped) return "Start DAW playback.";
        if (transport == DawPlaybackView::unknown && ! state.hostLive) return "Check DAW playback and output";
        return "Waiting for DAW output";
    }
    return nullptr;
}

// An ordinary closing phase is independent of a confirmed audible return.
constexpr const char* returnPhaseDisplayKey (const PostAppSnapshot& state) noexcept
{
    using Phase = PostAppSnapshot::Phase;
    if (state.phase == Phase::recovering || (state.phase == Phase::ready && state.awaitingAOutput))
        return state.awaitingAOutput ? "Waiting for DAW output" : "Ending comparison.";
    return nullptr;
}

// Ordinary display only. Seeing both inputs is not an accepted interval.
constexpr const char* firstPairWaitingDisplayKey (const PostAppSnapshot& state) noexcept
{
    return state.phase == PostAppSnapshot::Phase::matching && state.twoMix && state.hostLive
        && state.generation != 0 && state.selectedPid > 1 && state.dawSignal && state.appSignal
        && !state.matchPaused && !showsAppReturnPending (state) && !state.dawRejected
        && state.matchPercent == 0 && state.dawTicks == 0 && state.appTicks == 0
        ? "Waiting for measurement" : nullptr;
}

inline const char* matchDisplayHint (MatchDisplay state) noexcept
{
    switch (state)
    {
        case MatchDisplay::confirming: return "Confirming the level match";
        case MatchDisplay::previousDawMissing: return "Last match: no DAW input";
        case MatchDisplay::previousAppMissing: return "Last match: no APP input";
        case MatchDisplay::previousBothMissing: return "Last match: no inputs";
        case MatchDisplay::previousAppUnconfirmed: return "Last match: APP unconfirmed";
        case MatchDisplay::previousDawSelected: return "Last match kept: DAW";
        default: return nullptr;
    }
}
}
