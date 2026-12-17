#pragma once
#include "HyphaWatchReferenceState.h"
#include "kirin_hypha_reference_board_ffi.h"
#include "reference_audition/ReferenceVersionIdentify.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace hypha::watch_reference_version_state
{
inline KirinWatchReferenceVersionStateV1 capture (const reference_audition::Snapshot& snapshot,
    const reference_audition::VisualViewChoice& view, uint8_t group,
    const reference_audition::VersionIdentity* identification, bool audibleHeard)
{
    using namespace reference_audition;
    KirinWatchReferenceVersionStateV1 out {};
    out.confidence = std::numeric_limits<double>::quiet_NaN();
    out.media_remaining_ms = UINT32_MAX;
    if (snapshot.comparisonSlot != 1 || !snapshot.versionSelection || snapshot.blindPhase != BlindPhase::inactive) return out;
    const auto& role = *snapshot.versionSelection;
    const auto ownId = role.presetId + "/" + role.checkId + "/" + role.candidateId;
    const auto selected = snapshot.selectedVersionId.isNotEmpty();
    const bool exact = selected && ownId == snapshot.selectedVersionId && !role.selectionRetargeting;
    out.selected_key = watch_reference_state::opaque ("version", snapshot.selectedVersionId);
    out.selection = !selected ? 0u : snapshot.versionAuto ? 2u : 1u;
    out.alignment = !selected ? 0u : exact && snapshot.versionReady && role.auditionPages == AuditionPageState::ready
        ? 2u : role.state == RuntimeState::verifying || snapshot.versionMediaWaiting || role.selectionRetargeting ? 3u : 1u;
    out.switching = role.publicationReturn != 0 ? 3u
        : snapshot.switchingSlot == 1 || role.songSwitchSettling || role.selectionRetargeting ? 2u
        : exact && snapshot.versionReady ? 1u : 0u;
    if (exact && audibleHeard && snapshot.audibleComparisonSlot == 1 && !role.songSwitchSettling && role.bSelected
        && role.transportPlaying && snapshot.switchingSlot != 1 && role.auditionPages == AuditionPageState::ready)
        out.audible_key = out.selected_key; // Selection can remain prepared when playback stops; audible status cannot.
    if (identification != nullptr && !identification->matches.empty())
    {
        out.auto_state = identification->autoId.isEmpty() ? 3u
            : selected && snapshot.versionAuto && identification->autoId == snapshot.selectedVersionId ? 1u
            : selected ? 2u : 0u;
        if (identification->autoId.isNotEmpty())
        {
            const auto found = std::find_if (identification->matches.begin(), identification->matches.end(),
                [&] (const auto& candidate) { return candidate.eligible && candidate.versionId == identification->autoId; });
            if (found != identification->matches.end() && std::any_of (snapshot.versions.begin(), snapshot.versions.end(),
                    [&] (const auto& candidate) { return candidate.id == found->versionId; }))
            {
                out.candidate_rank = static_cast<uint32_t> (found - identification->matches.begin() + 1);
                out.candidate_key = watch_reference_state::opaque ("version", found->versionId);
                out.confidence = found->agreement;
            }
        }
    }
    if (exact || !selected)
    { out.media_state = role.watchVersionMedia; out.media_remaining_ms = role.watchVersionRemainingMs; out.content_match = role.watchVersionContent; }
    const auto* timeline = snapshot.visualTimeline.get();
    const auto* source = timeline ? timeline->binding.source.get() : nullptr;
    if (group == 6 && view.valid() && !view.follow) out.whole_selection = 2u;
    else if (group == 6) out.whole_selection = view.valid() && view.follow ? 3u : 1u;
    else out.whole_selection = 2u;
    if (!exact || !source || timeline->binding.hidden || !role.detailedMeasurement
        || timeline->binding.boardRole != KIRIN_REF_BOARD_ROLE_V
        || source->sourceFileSha256 != role.detailedMeasurement->sourceFileSha256
        || source->sourcePcmSha256 != role.detailedMeasurement->sourcePcmSha256) return out;
    const auto& audio = source->audio;
    if (audio.sampleRateHz < 8000 || audio.sampleRateHz > 384000 || audio.totalSampleFrames <= 0) return out;
    if (out.whole_selection == 1)
    { out.start = 0; out.end = audio.totalSampleFrames; out.rate = static_cast<uint32_t> (audio.sampleRateHz); }
    else if (view.valid() && view.sourceHash == source->sourceFileSha256)
    {
        const auto start = std::floor (view.start * static_cast<double> (audio.sampleRateHz));
        const auto end = std::ceil (view.end * static_cast<double> (audio.sampleRateHz));
        if (start >= 0.0 && end > start && end <= static_cast<double> (audio.totalSampleFrames) && end < 9007199254740992.0)
        { out.start = static_cast<int64_t> (start); out.end = static_cast<int64_t> (end); out.rate = static_cast<uint32_t> (audio.sampleRateHz); }
    }
    return out;
}
}
