#pragma once
#include "reference_audition/ReferenceAuditionController.h"
#include "reference_audition/ReferenceKirinSpectrum.h"
#include "kirin_hypha_display_ffi.h"
#include "kirin_hypha_reference_board_ffi.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <cstdint>
#include <iterator>
#include <juce_cryptography/juce_cryptography.h>

namespace hypha::watch_reference_state
{
inline uint64_t opaque (const char* kind, const juce::String& id)
{
    if (id.isEmpty()) return 0;
    // These keys are comparable only within this process; paired recipients
    // must not receive a raw ID or a reversible polynomial string token.
    static const auto secret = juce::Uuid().toString();
    const auto material = juce::String (kind) + ":" + id + ":" + secret;
    const auto digest = juce::SHA256 (material.toRawUTF8(), material.getNumBytesAsUTF8()).getRawData();
    const auto* bytes = static_cast<const uint8_t*> (digest.getData());
    uint64_t compact = 0;
    for (unsigned i = 0; i < 8; ++i) compact = (compact << 8) | bytes[i];
    return compact;
}
inline uint8_t roleCode (int slot) noexcept { return slot == 1 ? 3u : slot == 2 ? 2u : slot == 3 ? 1u : 0u; }

// Local REFERENCE and Watch distinguish a requested side from the same role actually rendered.
inline bool renderedAudition (const reference_audition::Snapshot& s, int slot) noexcept
{
    if (slot == 0 || ! s.transportPlaying || ! s.transportPositionValid
        || s.audibleComparisonSlot != slot || s.renderedComparisonSlot != slot) return false;
    const auto* role = slot == 1 ? s.versionSelection.get() : slot == 2 ? s.checkSelection.get()
        : slot == 3 ? s.referenceSelection.get() : nullptr;
    return role != nullptr && role->bSelected && role->auditionBuffered;
}

inline KirinWatchReferenceStateV1 capture (const reference_audition::Snapshot& s,
    const juce::String& owningRole, uint64_t revision)
{
    using namespace reference_audition;
    KirinWatchReferenceStateV1 out {};
    out.revision = revision;
    out.follow_offset_s = std::numeric_limits<double>::quiet_NaN();
    if (s.referenceEditorEpoch == 0 || ! s.libraryReceived || s.blindPhase != BlindPhase::inactive) return out;
    const auto slot = s.comparisonSlot;
    const auto* role = slot == 1 ? s.versionSelection.get() : slot == 2 ? s.checkSelection.get()
        : slot == 3 ? s.referenceSelection.get() : nullptr;
    if (! role || role->blindPhase != BlindPhase::inactive) return out;
    out.role = roleCode (slot);
    out.flags = owningRole == (slot == 2 ? "C" : slot == 3 ? "B" : "") ? 1u : 0u;
    const auto cue = role->presetId + "/" + role->checkId + "/" + role->candidateId + "/" + role->cueId;
    const auto song = role->presetId + "/" + role->checkId + "/" + role->candidateId;
    const bool cueSelected = slot != 1 && (slot != 2 || !s.visualPreferences || !s.visualPreferences->checkSong());
    if (cueSelected) out.flags |= 2u;
    out.keys[0] = opaque ("set", slot == 3 ? s.selectedSongSetId : role->presetId);
    out.keys[1] = opaque ("check", role->checkId.isEmpty() ? juce::String {} : role->presetId + "/" + role->checkId);
    out.keys[2] = role->candidateId.isNotEmpty() ? opaque ("song", song) : 0u;
    out.keys[3] = role->cueId.isNotEmpty() ? opaque ("cue", cue) : 0u;
    out.keys[4] = cueSelected ? (out.keys[3] ? opaque ("cue_scope", cue) : 0u)
        : out.keys[2] ? opaque ("song_scope", song) : 0u;
    const bool selectionChanging = role->selectionRetargeting || role->songSwitchSettling
        || (slot == 3 && s.selectedSongId.isNotEmpty() && s.selectedSongId != song);
    const bool confirmedRole = slot != 1 && out.keys[2] && !selectionChanging
        && (slot != 3 || s.selectedSongId == song) && role->state == RuntimeState::ready;
    const bool following = confirmedRole && s.followA && role->followA;
    out.follow_mode = following ? out.role : 0u;
    // The default 0 seconds does not prove a FOLLOW mapping exists yet.
    if (following && role->transportPositionValid && (role->followHostRateSample >= 0 || role->followOutside != 0))
        out.follow_offset_s = role->followOffsetSeconds;
    const bool confirmedCue = confirmedRole && out.keys[3];
    if (confirmedCue)
    {
        out.flags |= 4u;
        if (!following && !s.followA && (role->cueLoops || role->cueWraps)) out.flags |= 8u;
    }
    const auto* detail = role->detailedMeasurement.get();
    if (slot == 2)
    {
        const std::array<const char*, 8> allowed { "waveform", "spectrum_full", "spectrum_low", "balance",
                                                    "loudness", "dynamics", "transient", "stereo" };
        for (size_t i = 0; i < std::min (role->viewBindings.size(), std::size (out.view_names)); ++i)
        {
            const auto found = std::find_if (allowed.begin(), allowed.end(), [&] (const char* name) { return role->viewBindings[i] == name; });
            if (found != allowed.end()) out.view_names[i] = static_cast<uint8_t> (found - allowed.begin() + 1);
            if (selectionChanging)
            {
                if (out.view_names[i] != 0) out.view_ready[i] = 1u;
            }
            else if (role->state == RuntimeState::ready || role->state == RuntimeState::verifying)
            {
                const auto id = out.view_names[i];
                const auto& selected = cueSelected ? role->cueSpectrum : role->songSpectrum;
                const auto hasSpectrum = [&] (double top)
                {
                    const auto inBand = [top] (double hz) { return std::isfinite (hz) && hz >= 20.0 && hz <= top; };
                    // C42 readiness describes the selected scope, not a substitute
                    // curve that the local panel can explicitly label while waiting.
                    if (!selected) return false;
                    const auto size = selected->centersHz.size();
                    return size > 0 && selected->medianDb.size() == size && selected->p10Db.size() == size
                        && selected->p90Db.size() == size
                        && std::any_of (selected->centersHz.begin(), selected->centersHz.end(), inBand);
                };
                const bool ready = (id == 2 || id == 3) ? hasSpectrum (id == 3 ? 300.0 : 20000.0)
                    : id == 4 ? selected && std::any_of (selected->balanceDb.begin(), selected->balanceDb.end(), hasCheckBalanceLevel)
                    : detail != nullptr && (id == 1 ? detail->waveform.has_value()
                    : id == 5 ? detail->loudness.has_value() : id == 6 ? detail->dynamics.has_value()
                    : id == 7 ? detail->transient.has_value() : id == 8 && detail->stereo.has_value());
                if (ready) out.view_ready[i] = 2u;
                else if (role->state == RuntimeState::verifying) out.view_ready[i] = 1u;
            }
        }
    }
    if (slot == 3 && s.selectedSongId.isEmpty()) return out;
    if (selectionChanging) { out.measure_state = 1u; return out; }
    out.measure_state = cueSelected ? (role->cueLevelAvailable && role->cueSpectrum ? 2u : 0u)
        : (role->songSpectrum && std::isfinite (role->songIntegratedLoudness) ? 2u : 0u);
    if (!out.measure_state && role->state == RuntimeState::verifying) out.measure_state = 1u;
    if (!s.visualTimeline || !detail) return out;
    const auto& binding = s.visualTimeline->binding;
    const auto board = slot == 2 ? KIRIN_REF_BOARD_ROLE_C : slot == 1 ? KIRIN_REF_BOARD_ROLE_V : 0u;
    if (binding.hidden || binding.boardRole != board || !binding.source || role->selectionRetargeting
        || binding.presetId != role->presetId || binding.checkId != role->checkId
        || role->candidateId.isEmpty() || binding.candidateId != role->candidateId || binding.cueId != role->cueId
        || binding.source->sourceFileSha256 != detail->sourceFileSha256
        || binding.source->sourcePcmSha256 != detail->sourcePcmSha256) return out;
    const auto& audio = binding.source->audio;
    if (audio.sampleRateHz < 8000 || audio.sampleRateHz > 384000 || audio.channels < 1 || audio.channels > 2)
        return out;
    out.sample_rate = static_cast<uint32_t> (audio.sampleRateHz);
    out.song_end = audio.totalSampleFrames;
    if (role->cueId.isNotEmpty() && binding.sourceCueStartSample >= 0
        && binding.sourceCueEndSample > binding.sourceCueStartSample && binding.sourceCueEndSample <= out.song_end)
    { out.cue_start = binding.sourceCueStartSample; out.cue_end = binding.sourceCueEndSample; }
    // Version does not use this A window, and SONG's A timeline is from start.
    if (slot != 1 && cueSelected && s.visualPreferences
        && s.aWindowTarget.slot == slot && s.aWindowTarget.epoch != 0)
    {
        const auto wanted = s.visualPreferences->aWindows().blocksOf (slot, binding.cueLengthBlocks);
        if (wanted > 0 && wanted <= aWindowMaximumBlocks && binding.aDisplayWindowBlocks == wanted)
            out.a_window_blocks = static_cast<uint32_t> (wanted);
    }
    return out;
}
}
