#pragma once

#include "HyphaReferenceComponent.h"
#include "HyphaReferenceSourcePreparation.h"
#include "HyphaReferenceStages.h"
#include "reference_audition/ReferenceAuditionController.h"

// The Reference runtime's snapshot as the REFERENCE page states it: its readiness, source kind,
// rejections, options and Blind phase, and where B and C each stand (INV-S41).
namespace hypha::reference_ui::runtime_view
{
inline hypha::reference_ui::Readiness referenceReadiness (
    hypha::reference_audition::RuntimeState state) noexcept
{
    using Input = hypha::reference_audition::RuntimeState;
    using Output = hypha::reference_ui::Readiness;
    switch (state)
    {
        case Input::disconnected: return Output::disconnected;
        case Input::waiting:      return Output::waiting;
        case Input::verifying:    return Output::verifying;
        case Input::ready:        return Output::ready;
        case Input::rejected:     return Output::rejected;
    }
    return Output::disconnected;
}
inline juce::String sourceLabel (const juce::String& kind)
{
    if (kind == "work_version") return "WORK VERSION";
    if (kind == "catalog_track" || kind == "catalog") return "CATALOG";
    return "KIRIN OS";
}
inline bool formatUnreadableCode (const juce::String& code) noexcept
{ return code == "reference_library_rejected" || code == "reference_manifest_rejected"; }
inline juce::String rejectedStatus (const juce::String& code)
{
    if (code == "reference_reattach_choose_source") return "A stays live. Choose the source again.";
    if (code == "reference_source_read_failed" || code == "reference_source_revalidating")
        return stageLine (SourceStep::retryingSource, 0); // known transient; do not expose an internal code as a terminal failure
    if (formatUnreadableCode (code))
        return "REFERENCE FORMAT UNREADABLE / UPDATE KIRIN OS AND HYPHA";
    if (code == reference_audition::sourceReadBlocked) return stageLine (SourceStep::sourceReadBlocked, 0);
    if (code == "reference_source_cache_full") return "NOT ENOUGH DISK SPACE / FREE DISK SPACE";
    if (code == "reference_source_copy_failed") return "REFERENCE COPY FAILED / CHECK TEMPORARY STORAGE";
    if (code.startsWith ("reference_library_") || code.startsWith ("reference_manifest_"))
        return "REFERENCE PUBLICATION INVALID / PUBLISH AGAIN IN KIRIN OS";
    if (code == "source_changed") return "SOURCE CHANGED / PREPARE AGAIN IN KIRIN OS";
    if (code == "source_decode_failed" || code == "reference_source_decode_failed")
        return "AUDIO COULD NOT BE DECODED / CHECK THE AUDIO FILE IN KIRIN OS";
    if (code == "source_open_failed" || code == "reference_source_open_failed" || code == "reference_source_unavailable")
        return "SOURCE COULD NOT BE OPENED / CHECK THE LOCATION IN KIRIN OS";
    if (code == "sample_rate_unsupported") return stageLine (SourceStep::sourceRateDiffers, 0);
    if (code == "reference_source_empty") return stageLine (SourceStep::sourceEmpty, 0);
    if (code == "reference_source_length_unsupported") return stageLine (SourceStep::sourceLengthUnsupported, 0);
    if (code == "reference_source_changed") return "SOURCE CHANGED / PREPARE AGAIN IN KIRIN OS";
    if (code == "reference_source_audio_mismatch")
        return "SOURCE FORMAT CHANGED / VERIFY IN KIRIN OS";
    // 2026-10-18：知らない理由を「Kirin OS で準備し直す」と推測しない（Kirin OS では準備済みで直す手段が無かった）。
    if (code == "channel_layout_unsupported") return "STEREO SOURCE ON A MONO TRACK / USE A STEREO TRACK";
    if (code == "reference_source_receipt_rejected") return "SOURCE RECORD DOES NOT MATCH / PREPARE AGAIN IN KIRIN OS";
    if (code == "reference_source_contract_rejected") return "SOURCE RECORD NOT READ / UPDATE KIRIN OS AND HYPHA";
    if (code.startsWith ("reference_preset_") || code == "reference_work_invalid"
        || code == "reference_global_preset_catalog_rejected")
        return "REFERENCE PUBLICATION INVALID / PUBLISH AGAIN IN KIRIN OS";
    // 文の無い理由は、コードを状態の行にも出す（コードが無ければ、無いと言う）。
    return code.isNotEmpty() ? "SOURCE NOT USABLE IN HYPHA / CHOOSE ANOTHER SOURCE / REASON CODE " + code
                             : juce::String ("SOURCE NOT USABLE IN HYPHA / NO REASON CODE / CHOOSE ANOTHER SOURCE");
}
inline std::vector<hypha::reference_ui::SelectionOption> selectionOptions (
    const std::vector<hypha::reference_audition::RuntimeSelectionOption>& input)
{
    std::vector<hypha::reference_ui::SelectionOption> output;
    output.reserve (input.size());
    for (const auto& item : input)
    {
        const juce::String preparing (item.requiresPreparation ? "  /  PREPARE" : "");
        output.push_back ({ item.id, item.label + preparing, item.checkLabel,
                            item.itemLabel.isEmpty() ? juce::String() : item.itemLabel + preparing,
                            item.workId, item.versionId, false, 0, item.sourceIdentityKey, item.revisionId });
    }
    return output;
}
inline hypha::reference_ui::BlindPhase referenceBlindPhase (
    hypha::reference_audition::BlindPhase phase,
    bool available) noexcept
{
    using Input = hypha::reference_audition::BlindPhase;
    using Output = hypha::reference_ui::BlindPhase;
    switch (phase)
    {
        case Input::active:      return Output::active;
        case Input::revealed:    return Output::revealed;
        case Input::invalidated: return Output::invalidated;
        case Input::starting:    return Output::starting;
        case Input::inactive:    return available ? Output::available : Output::unavailable;
    }
    return Output::unavailable;
}

// Where one slot stands from its own snapshot; `playing` is A as the page shows it.
// 断られた音源の段階（理由ごとに直し方が違う）。
inline SourceStep rejectedStep (const juce::String& code)
{
    if (code == "reference_source_cache_full") return SourceStep::cacheSpaceUnavailable;
    if (code == "reference_source_copy_failed") return SourceStep::cacheWriteFailed;
    if (code == reference_audition::sourceReadBlocked) return SourceStep::sourceReadBlocked;
    if (code == "source_changed" || code == "reference_source_changed") return SourceStep::sourceChanged;
    if (code == "reference_source_audio_mismatch") return SourceStep::sourceFormatChanged;
    if (code == "source_open_failed" || code == "reference_source_open_failed")
        return SourceStep::sourceUnopenable;
    if (code == "source_decode_failed" || code == "reference_source_decode_failed")
        return SourceStep::sourceDecodeFailed;
    if (code == "sample_rate_unsupported") return SourceStep::sourceRateDiffers;
    if (code == "reference_source_empty") return SourceStep::sourceEmpty;
    if (code == "reference_source_length_unsupported") return SourceStep::sourceLengthUnsupported;
    if (code == "channel_layout_unsupported") return SourceStep::channelsDiffer;
    if (code == "reference_source_receipt_rejected") return SourceStep::sourceRecordMismatch;
    if (code == "reference_source_contract_rejected") return SourceStep::sourceRecordUnsupported;
    // 状態の行（rejectedStatus）が「公開を読めない / Kirin OS で再公開」と言う理由は、案内も同じことを言う。
    if (code.startsWith ("reference_preset_") || code == "reference_work_invalid"
        || code == "reference_global_preset_catalog_rejected")
        return SourceStep::publicationInvalid;
    return SourceStep::attention;
}

inline bool specificMediaRejection (SourceStep step) noexcept
{
    return step == SourceStep::sourceDecodeFailed || step == SourceStep::sourceRateDiffers
        || step == SourceStep::sourceEmpty || step == SourceStep::sourceLengthUnsupported;
}

// 断られた役の理由のコード（案内に残す。断られていなければ空）。
inline juce::String rejectionCodeOf (const reference_audition::Snapshot& slot)
{
    return slot.state == reference_audition::RuntimeState::rejected ? slot.rejectionCode : juce::String {};
}

inline SourceStep slotStep (const reference_audition::Snapshot& slot, bool playing,
                            const reference_audition::Snapshot* comparison = nullptr)
{
    using Runtime = reference_audition::RuntimeState;
    const auto& code = slot.rejectionCode;
    if (slot.sourceRefused) return SourceStep::sourceReadBlocked; // known before the role publishes it
    switch (slot.state)
    {
        case Runtime::ready:
            if (slot.auditionPages == reference_audition::AuditionPageState::sourceUnavailable)
                return slot.sourceFailureReason.isEmpty() || slot.sourceFailureReason == "reference_source_revalidating"
                    ? SourceStep::retryingSource : rejectedStep (slot.sourceFailureReason);
            if (slot.auditionPages == reference_audition::AuditionPageState::readFailed) return SourceStep::sourceUnavailable;
            return ! playing ? SourceStep::playDaw
                 : slot.auditionOutsideCue ? SourceStep::outsideCue
                 : slot.followOutside > 0 ? SourceStep::pastSongEnd : slot.followOutside < 0 ? SourceStep::beforeSongStart
                  : slot.auditionBuffered ? SourceStep::ready
                 : slot.sourceKind == "work_version"
                     && slot.auditionPages == reference_audition::AuditionPageState::outsideSource ? SourceStep::outsideVersion
                 : slot.sourceKind == "work_version"
                     && (slot.auditionPages == reference_audition::AuditionPageState::positionUnknown
                         || slot.auditionPages == reference_audition::AuditionPageState::mappingUnstable)
                     ? SourceStep::preparing : SourceStep::loadingAudio;
        case Runtime::verifying: return SourceStep::verifyingSource;
        case Runtime::rejected: return rejectedStep (code);
        case Runtime::waiting:
            if (slot.initialSourceDeferred) return SourceStep::openHyphaReference;
            if (code == reference_audition::versionLevelUnavailable) return SourceStep::sourceLevelUnavailable;
            if (code == "reference_source_revalidating") return SourceStep::verifyingSource;
            if (code == "reference_blind_gain_unavailable" || code == "reference_blind_calibration_unavailable")
                return playing ? SourceStep::levelCalibrationUnavailable : SourceStep::playDaw;
            if (code == "reference_source_cache_full" || code == "reference_source_copy_failed") return rejectedStep (code);
            if (code == "reference_alignment_waiting_for_content")
                return playing ? SourceStep::aligning : SourceStep::playDaw;
            if (code == "reference_alignment_no_match") return SourceStep::noMatchingPassage;
            if (code == "reference_alignment_ambiguous") return SourceStep::playAnotherPassage;
            if (code == "reference_checks_empty") return SourceStep::enableCheck;
            if (code == "reference_candidates_empty" || code == "reference_cues_empty")
                return SourceStep::chooseSource;
            if (code == "reference_source_unavailable")
                return unavailableSourcePreparation (comparison != nullptr ? *comparison : slot, slot) == SourcePreparation::pending
                    ? SourceStep::preparing : SourceStep::sourceUnavailable;
            // The source is read again by itself: a press is kept, so this is a wait and not the end.
            if (code == "reference_source_read_failed") return SourceStep::retryingSource;
            if (code == "reference_selection_unavailable") return SourceStep::savedChoiceUnavailable;
            if (code == "reference_version_unselected") return SourceStep::chooseVersion;
            return SourceStep::preparing;
        case Runtime::disconnected: break;
    }
    return SourceStep::waitingForKirinOs;
}

// Kirin OS からまだ何も届いていない役：Kirin OS が開いていれば届くのを待ち（上限あり）、閉じていれば開くのが直し方。
inline bool formatUnreadable (const reference_audition::Snapshot& snapshot) noexcept
{
    return snapshot.state == reference_audition::RuntimeState::rejected
        && formatUnreadableCode (snapshot.rejectionCode);
}
inline SourceStep libraryStep (const reference_audition::Snapshot& comparison)
{
    return formatUnreadable (comparison) ? SourceStep::attention
         : comparison.osOnline ? SourceStep::waitingForKirinOs : SourceStep::openKirinOs;
}

// B（REF）の段階：Kirin OS からの届き方と B セットも含める。B セットが無ければ Hypha に出すのが直し方、sets.json を
// 形ごと読めなければ更新が直し方（名前で言える項目を外したことは知らせが言う）。
inline SourceStep referenceStep (const reference_audition::Snapshot& comparison, const reference_audition::Snapshot& slot,
                                 bool aAvailable)
{
    return formatUnreadable (slot) ? SourceStep::attention
         : ! comparison.libraryReceived ? libraryStep (comparison)
         : comparison.songSets.empty() ? (comparison.songSetsIssue.isNotEmpty() ? SourceStep::setsNotRead : SourceStep::rankSet)
         : slotStep (slot, aAvailable, &comparison);
}

// V switching Versions keeps the old Version playing while the new one is positioned (the runtime publishes
// the old one until the new is ready). The names of both while the old V is really heard and they differ; else
// empty. V selected is not V heard: while its pages starve or are not ready, A plays (auditionBuffered is false)
// and the loading guidance stays.
inline void setVersionSwitch (State& state, const reference_audition::Snapshot& comparison)
{
    state.versionPlaying = state.versionPositioning = {};
    if (comparison.audibleComparisonSlot != 1 || comparison.versionSelection == nullptr
        || comparison.selectedVersionId.isEmpty() || ! comparison.transportPlaying) return;
    const auto& version = *comparison.versionSelection;
    if (! version.bSelected || ! version.auditionBuffered) return;
    const auto playing = version.presetId + "/" + version.checkId + "/" + version.candidateId;
    if (playing == comparison.selectedVersionId) return;
    const auto name = [&comparison] (const juce::String& id)
    {
        for (const auto& option : comparison.versions)
            if (option.id == id) return option.label;
        return juce::String {};
    };
    if (name (playing).isEmpty() || name (comparison.selectedVersionId).isEmpty()) return;
    state.versionPlaying = name (playing);
    state.versionPositioning = name (comparison.selectedVersionId);
}

// B and C side by side: B needs a Version registered and chosen, and the chosen one applied.
inline void setSourceSteps (State& state, const reference_audition::Snapshot& comparison)
{
    const auto& version = comparison.versionSelection ? *comparison.versionSelection : comparison;
    const auto& check = comparison.checkSelection ? *comparison.checkSelection : comparison;
    const auto chosen = version.presetId + "/" + version.checkId + "/" + version.candidateId;
    state.versionStep = formatUnreadable (version) ? SourceStep::attention : ! version.libraryReceived ? libraryStep (comparison)
        : comparison.versions.empty() ? SourceStep::registerVersion
        : comparison.selectedVersionId.isEmpty() ? SourceStep::chooseVersion
        : comparison.selectedVersionId != chosen ? SourceStep::preparing
        : rejectionCodeOf (version) == "reference_reattach_choose_source" ? SourceStep::reattachChooseSource
        : slotStep (version, state.aAvailable, &comparison);
    state.checkStep = formatUnreadable (check) ? SourceStep::attention : ! check.libraryReceived ? libraryStep (comparison) : slotStep (check, state.aAvailable, &comparison);
    state.versionRejectionCode = (version.libraryReceived || formatUnreadable (version)) ? rejectionCodeOf (version) : juce::String {};
    state.checkRejectionCode = (check.libraryReceived || formatUnreadable (check)) ? rejectionCodeOf (check) : juce::String {};
    setVersionSwitch (state, comparison);
}

// CHECK SET。Kirin OS で「Hypha に出す」順位を付けた CHECK セット（最大 3）だけを順位の順に出し、
// 「1 / 3」を添える。順位が無い（sets.json が無い・古い Kirin OS）ときは今までどおりすべての Preset。
// 選んでいる Preset は順位が無くても残す（選び直すまで消さない。C の音を勝手に替えない）。2026-10-18：Kirin OS で
// Hypha に出さなくなったことを「NOT SENT TO HYPHA」と添えて言う（黙って残すと、外したことが伝わらなかった）。
inline void rankCheckSets (State& state, const std::vector<reference_audition::RuntimeCheckSetRank>& ranks)
{
    if (ranks.empty()) return;
    std::vector<SelectionOption> ranked;
    const auto count = juce::String (static_cast<int> (ranks.size()));
    for (const auto& rank : ranks)
        for (const auto& option : state.presets)
            if (option.id == rank.presetId)
                ranked.push_back ({ option.id, option.label + "   " + juce::String (rank.rank) + " / " + count });
    for (const auto& option : state.presets)
        if (option.id == state.presetId
            && std::none_of (ranked.begin(), ranked.end(), [&option] (const auto& item) { return item.id == option.id; }))
            ranked.push_back ({ option.id, option.label + "   NOT SENT TO HYPHA" });
    state.presets = std::move (ranked);
}

inline juce::String matchFailureText (reference_audition::MatchFailure failure)
{
    using Failure = reference_audition::MatchFailure;
    switch (failure)
    {
        case Failure::liveLevelUnavailable: return "Level match needs A measurements. Keep playing A, then select again.";
        case Failure::sourceLevelUnavailable: return "Source measurements are missing. Prepare this source again in Kirin OS.";
        case Failure::ceilingExceeded: return "MATCH over safe limit. A plays. Choose another song.";
        case Failure::none: return {};
    }
    return {};
}

}
