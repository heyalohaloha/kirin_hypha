#pragma once
#include "ReferenceAuditionController.h"
#include <algorithm>

namespace hypha::reference_audition
{
inline int soundingMenuSlot (int audible, int switching, const PendingAuditionView& pending)
{
    const int slot = audible >= 2 ? audible : switching >= 2 ? switching : pending.waiting() ? pending.slot : 0;
    return slot == 2 || slot == 3 ? slot : 0;
}
inline int soundingMenuSlot (const Snapshot& now)
{ return soundingMenuSlot (now.audibleComparisonSlot, now.switchingSlot, now.pendingAudition); }

struct CheckMenuChoice
{
    enum class Result { current, missing, changed, refused };
    const juce::String preset, check, song, playback;
    const std::uint64_t selection;
    const std::int64_t manifest;

    explicit CheckMenuChoice (const Snapshot& slot)
        : preset (slot.presetId), check (slot.checkId), song (slot.candidateId), playback (slot.playbackIdentity),
          selection (slot.selectionGeneration), manifest (slot.manifestRevision) {}

    Result inspect (const Snapshot* current) const
    {
        if (current == nullptr) return Result::changed; // No inventory receipt: absence is not known.
        if (current->presetId != preset || current->checkId != check) return Result::changed;
        if (current->rejectionCode == "reference_selection_unavailable"
            || current->rejectionCode == "reference_candidates_empty"
            || (! current->candidates.empty() && std::none_of (current->candidates.begin(), current->candidates.end(),
                [&] (const auto& row) { return row.id == song; })))
            return Result::missing;
        if (current->selectionGeneration != selection || current->manifestRevision != manifest
            || current->candidateId != song || current->playbackIdentity != playback || current->candidates.empty()) return Result::changed;
        return Result::current;
    }
};
}
