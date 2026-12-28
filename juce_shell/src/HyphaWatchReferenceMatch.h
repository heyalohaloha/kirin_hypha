#pragma once
#include "HyphaWatchReferenceState.h"
#include <cmath>
#include <limits>

namespace hypha::watch_reference_match
{
inline KirinWatchReferenceMatchV1 capture (const reference_audition::Snapshot& state, uint64_t revision, bool callbackLive)
{
    using namespace reference_audition;
    using Start = ReferenceStartIntent;
    KirinWatchReferenceMatchV1 out {};
    const auto missing = std::numeric_limits<double>::quiet_NaN();
    out.gain = out.peak_shortfall = out.range_shortfall = out.attenuation = missing;
    out.revision = revision;
    if (!state.referenceEditorEpoch || !state.libraryReceived || state.blindPhase != BlindPhase::inactive) return out;
    // Match is part of the selected role's board, not the preceding role's
    // audible publication. That preceding role can still be fading out.
    const auto slot = state.comparisonSlot ? state.comparisonSlot : state.audibleComparisonSlot;
    const auto* role = slot == 1 ? state.versionSelection.get() : slot == 2 ? state.checkSelection.get()
        : slot == 3 ? state.referenceSelection.get() : nullptr;
    if (!role || role->blindPhase != BlindPhase::inactive) return out;
    out.role = watch_reference_state::roleCode (slot);
    const bool original = role->comparisonFallbackOriginal;
    if (role->matchFailure == MatchFailure::ceilingExceeded) out.match_state = 3u;
    else if (role->matchFailure == MatchFailure::sourceLevelUnavailable) out.match_state = 4u;
    else if (role->matchFailure == MatchFailure::liveLevelUnavailable) out.match_state = 5u;
    else if (original) out.match_state = 6u;
    else if (role->tracking == TrackingState::following) out.match_state = 2u;
    else if (role->tracking == TrackingState::fixed) out.match_state = 1u;
    if (callbackLive && watch_reference_state::renderedAudition (state, slot) && role->state == RuntimeState::ready
        && !role->selectionRetargeting && !role->songSwitchSettling && role->transportPlaying && !original
        && role->tracking != TrackingState::none)
    {
        out.gain = role->appliedGainDb;
        out.range_shortfall = role->rangeShortfallDb;
    }
    if (role->matchFailure == MatchFailure::ceilingExceeded || std::isfinite (out.gain))
        out.peak_shortfall = role->peakShortfallDb;
    if (state.watchAReturning) out.lower_state = 2u;
    else if (std::isfinite (state.heldAttenuationDb) && state.heldAttenuationDb < 0.0)
    { out.lower_state = 1u; out.attenuation = state.heldAttenuationDb; }
    // An old failure may first reach Watch after the view reopens. Admit it
    // only during the original event's display window, not a new window at first projection.
    const auto failedAgeMs = juce::Time::getMillisecondCounterHiRes() - state.expiredCrossRoleWatchAtMs;
    if (state.expiredCrossRoleBlindId && state.expiredCrossRoleWatchAtMs >= 0.0
        && failedAgeMs >= 0.0 && failedAgeMs < 1500.0
        && (state.expiredCrossRoleSlot == 2 || state.expiredCrossRoleSlot == 3))
    { out.handoff_source = watch_reference_state::roleCode (state.expiredCrossRoleSlot); out.handoff_phase = 3u;
      out.handoff_attempt = state.expiredCrossRoleBlindId; }
    else if (state.watchCrossRoleWaiting && state.startIntent.kind == Start::Kind::versionBlind
        && (state.audibleComparisonSlot == 2 || state.audibleComparisonSlot == 3))
    {
        out.handoff_source = watch_reference_state::roleCode (state.audibleComparisonSlot);
        out.handoff_phase = state.startIntent.phase == Start::Phase::committing ? 2u : 1u;
    }
    return out;
}
}
