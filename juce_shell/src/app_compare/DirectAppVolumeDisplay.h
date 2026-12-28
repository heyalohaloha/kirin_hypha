#pragma once
#include "AppCompareMatch.h"
#include "PostHelperRefControl.h"

namespace hypha::app_compare
{
struct DirectAppVolumeDisplay
{
    const char* heading = nullptr;
    const char* level = nullptr;
    bool updated = false;
};

// A display projection only. Order is from one coherent ordinary producer
// for the current selection and match attempt, never from a UI/local clock.
// An unknown/ambiguous order leaves the existing instruction unchanged.
constexpr DirectAppVolumeDisplay directAppVolumeDisplay
    (const PostAppSnapshot& state, bool live, bool heard) noexcept
{
    using V = PostAppSnapshot::DirectVolume;
    using P = PostAppSnapshot::Phase;
    if (!live || !state.generation || state.directVolume == V::none)
        return {};
    // Matching again cannot help: no window counts while the app is not lowered.
    if (state.directVolume == V::unlowered)
        return {"App sound is also playing directly", "Press APP to choose again.", false};
    const bool direct = heard && state.directVolume == V::confirmed;
    // Preserve the direct playback warning. A new measurement already owns the level row.
    if (showingRematch (state))
        return {direct ? "App sound is also playing directly" : nullptr, nullptr, false};
    const auto& f = state.directLevelWindow;
    const bool updated = f && state.hostLive && state.twoMix && state.selectedPid > 1 && !showsAppReturnPending (state)
        && (state.phase == P::matching || state.phase == P::listening)
        && !state.matchPaused && state.matchPercent == 100 && state.initialAppGainKnown
        && f->comparisonGeneration == state.generation && f->currentAttempt != 0
        && f->acceptedAttempt == f->currentAttempt
        && f->latestVolumeChange != 0 && f->latestVolumeChange < f->windowBegan
        && f->windowBegan < f->windowCompleted && f->acceptedTicksPerSource == matchWindowTicks;
    return {direct ? "App sound is also playing directly" : updated ? nullptr : "App volume changed",
            updated ? "Level match updated" : "Match levels again", updated};
}
}
