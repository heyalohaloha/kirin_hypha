#pragma once
#include "HyphaReferenceComponent.h"
#include "HyphaLanguage.h"

namespace hypha::reference_ui
{
inline bool emptySongSetShown (const State& state)
{
    if (! state.separateComparisons || state.comparisonSlot != 3 || state.songSetId.isEmpty()
        || ! state.songs.empty() || state.songSetsIssue.isNotEmpty() || state.publicationIssue.isNotEmpty()) return false;
    for (const auto& option : state.songSets) if (option.id == state.songSetId) return true;
    return false;
}

inline juce::String emptySongSetNotice (const State& state)
{
    if (! emptySongSetShown (state)) return {};
    if (state.meterReferenceSong.isEmpty()) return i18n::tr ("No songs in this set.");
    return i18n::tr (u8"No songs in this set. Reference remains “%1”.")
        .replace ("%1", state.meterReferenceSong);
}
}
