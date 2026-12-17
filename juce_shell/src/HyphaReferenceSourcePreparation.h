#pragma once
#include "reference_audition/ReferenceAuditionController.h"

namespace hypha::reference_ui
{
enum class SourcePreparation { pending, unavailable, analysisFailed };

inline SourcePreparation unavailableSourcePreparation (const reference_audition::Snapshot& comparison,
                                                        const reference_audition::Snapshot& slot)
{
    if (! comparison.libraryReceived || slot.candidateId.isEmpty()) return SourcePreparation::unavailable;
    // The selected reader provides more specific evidence than the song-level advisory.
    if (slot.sourceFailureReason == "reference_source_revalidating") return SourcePreparation::pending;
    if (slot.sourceFailureReason.isNotEmpty()) return SourcePreparation::unavailable;
    const auto progress = comparison.libraryPreparation != nullptr
        ? comparison.libraryPreparation->find (slot.candidateId) : reference_audition::RuntimeSongPreparation {};
    if (progress.reason == "analysis_failed") return SourcePreparation::analysisFailed;
    if (progress.reason.isNotEmpty()) return SourcePreparation::unavailable;
    // Advisory progress can be ready/playable before this exact publication is usable here,
    // then expire. Only an actual acceptance or an explicit failure ends preparation.
    return SourcePreparation::pending;
}
}
