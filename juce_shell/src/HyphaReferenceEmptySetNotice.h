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

// Another set is on show and no song of it was chosen: B still plays the one chosen before, and the song field names it.
// Looked up in the list as it is now, so a song or a set that is gone names nothing.
template <typename SongSets>
juce::String songKeptFromAnotherSet (const SongSets& sets, const juce::String& shownSet, const juce::String& chosenSong)
{
    if (chosenSong.isNotEmpty())
        for (const auto& set : sets)
            if (set.id != shownSet)
                for (const auto& song : set.songs) if (song.id == chosenSong) return song.label;
    return {};
}

inline juce::String emptySongSetNotice (const State& state)
{
    if (! emptySongSetShown (state)) return {};
    if (state.meterReferenceSong.isEmpty()) return i18n::tr ("No songs in this set.");
    return i18n::tr (u8"No songs in this set. Reference remains “%1”.")
        .replace ("%1", state.meterReferenceSong);
}
}
