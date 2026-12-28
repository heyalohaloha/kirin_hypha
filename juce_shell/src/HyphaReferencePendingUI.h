#pragma once
#include "HyphaReferenceComponent.h"
#include "HyphaReferenceStages.h"
#include <string_view>

namespace hypha::reference_ui
{
// 再生中でも、準備が自動で進む段階（確認・読み込み・準備・位置合わせ）なら押した役を待たせ、準備でき次第鳴らす
// （押したことを捨てない。待ちの上限は HyphaReferencePreparationWatch.h が見張る）。
inline bool settlesByItself (SourceStep step) noexcept
{
    return automaticStage (step) && step != SourceStep::waitingForKirinOs;  // 段階の表で上限のある段階
}

// FOLLOW A で A の位置が曲の外：押したことを覚えて、A の位置が曲に入れば鳴らす（2026-11-11）。
inline bool waitsForSong (SourceStep step) noexcept
{
    return step == SourceStep::pastSongEnd || step == SourceStep::beforeSongStart;
}

inline bool canQueueSource (const State& state, bool version)
{
    const bool waits = settlesByItself (version ? state.versionStep : state.checkStep) || (! version && waitsForSong (state.checkStep))
        || (state.transportPlaying ? (version && state.versionStep == SourceStep::playAnotherPassage)
                                   : (version ? state.versionArmable : state.checkArmable));
    return state.separateComparisons && state.libraryReceived && waits
        && state.osAccess != os_access::State::unowned && !isBlindSession (state.blindPhase);
}

// B（REF）も止まっているあいだに押せば、再生で鳴る。再生中は準備が自動で進む段階なら待たせる。
inline bool canQueueReference (const State& state)
{
    const bool waits = settlesByItself (state.referenceStep) || waitsForSong (state.referenceStep)
        || (!state.transportPlaying && state.referenceArmable);
    return state.separateComparisons && state.libraryReceived && waits
        && state.osAccess != os_access::State::unowned && !isBlindSession (state.blindPhase);
}

inline juce::String pendingAuditionReason (const State& state)
{
    using Stage = reference_audition::PendingAuditionView::Stage;
    if (state.pendingAudition.reasonCode == "reference_resume_outside_version")
        return "PLAYHEAD OUTSIDE VERSION";
    if (state.pendingAudition.reasonCode == "reference_resume_realign_version")
        return stepText (SourceStep::aligning);
    if (state.pendingAudition.reasonCode == "reference_source_revalidating")
        return "VERIFYING SOURCE";
    if (state.pendingAudition.reasonCode == "reference_page_wait_slow")
        return "CHECKING";
    if (state.pendingAudition.reasonCode == "reference_audio_read_failed")
        return "AUDIO READ FAILED / CHECK THE FILE IN KIRIN OS";
    switch (state.pendingAudition.stage)
    {
        case Stage::play:
            return state.playbackWait == PlaybackWait::unknown ? "PLAY DAW" : playbackWaitText (state.playbackWait);
        case Stage::checking:
        {
            const auto step = state.pendingAudition.slot == 1 ? state.versionStep
                            : state.pendingAudition.slot == 3 ? state.referenceStep : state.checkStep;
            return step == SourceStep::ready ? "VERIFYING PLAYBACK" : stepText (step);
        }
        case Stage::level: return "MEASURING A LEVEL";
        case Stage::sourceChanged: return "SOURCE CHANGED";
        case Stage::safetyChanged: return "PLAYBACK CHANGED";
        case Stage::startFailed: return "COULD NOT SWITCH";
        case Stage::sourceLevelUnavailable: return "PREPARE SOURCE LEVEL IN KIRIN OS";
        case Stage::none: break;
    }
    return {};
}

inline juce::String pendingAuditionHeading (const State& state)
{
    return juce::String (state.pendingAudition.blind ? "BLIND" : roleLetter (state.pendingAudition.slot))
        + (state.pendingAudition.waiting() ? " WAIT" : " STOPPED");
}

// 押した役は macOS に断られたが、鳴っている音はそのまま続く時の知らせ。止まった物は無いので「停止」とは言わない。
inline juce::String refusedAsideText (const reference_audition::PendingAuditionView& aside)
{
    if (aside.slot < 1 || aside.slot > 3 || aside.stage == reference_audition::PendingAuditionView::Stage::none) return {};
    const auto letter = juce::String (aside.blind ? "BLIND" : roleLetter (aside.slot));
    if (aside.reasonCode == reference_audition::sourceReadBlocked)
        return juce::String ("%1 cannot start: allow the DAW in System Settings.").replace ("%1", letter);
    if (aside.reasonCode == reference_audition::sourceReadInterrupted)
        return juce::String ("Press %1 to start it.").replace ("%1", letter);
    return {};
}

// macOS に断られた押しか（鳴っている音の横の答えでも、A へ戻した答えでも）。
inline bool pressRefused (const reference_audition::PendingAuditionView& aside, const reference_audition::PendingAuditionView& pending, int slot)
{ return (aside.slot == slot && ! aside.blind) || (pending.slot == slot && ! pending.blind && pending.refused()); }

// 同じ答えは 1 回だけ知らせる：役・理由・どの断りへの答えかのどれかが替われば新しい答え。
inline bool newRefusedAside (const reference_audition::PendingAuditionView& shown,
                             const reference_audition::PendingAuditionView& now)
{
    return refusedAsideText (now).isNotEmpty()
        && (shown.slot != now.slot || shown.blind != now.blind || shown.reasonCode != now.reasonCode || shown.answered != now.answered);
}

// 足元で言った断りの答えがまだ続いているか。答えは、鳴っている音の横（aside）か状態の行（main）のどちらかに立っている。
// その行が終わった・別の理由に替わった（許可が戻った）ら、足元の古い言葉も下げる。
inline bool refusalAnswerStands (const reference_audition::PendingAuditionView& told, bool toldOnMain,
                                 const reference_audition::PendingAuditionView& aside, const reference_audition::PendingAuditionView& main)
{
    if (! toldOnMain) return aside.slot != 0;
    return ! main.waiting() && main.slot == told.slot && main.blind == told.blind && main.reasonCode == told.reasonCode
        && main.answered == told.answered;
}

// READY の印を消すのは、断りを持つ snapshot が公開している曲だけ。選んだばかりの次の曲は消さない。
template <class RoleSnapshot>
bool publishedSongRefused (const RoleSnapshot* role, const juce::String& songId)
{
    return role != nullptr && (role->sourceRefused || role->lookRefused)
        && songId == role->presetId + "/" + role->checkId + "/" + role->candidateId;
}

inline juce::String versionStoppedText (const State& state)
{
    using Stage = reference_audition::PendingAuditionView::Stage;
    const auto& code = state.pendingAudition.reasonCode.isNotEmpty() ? state.pendingAudition.reasonCode : state.versionRejectionCode;
    const auto stage = state.pendingAudition.stage;
    if ((stage == Stage::sourceChanged || stage == Stage::startFailed) && code == "reference_audio_read_failed")
        return "V STOPPED / AUDIO READ FAILED / CHECK THE FILE IN KIRIN OS";
    if (stage == Stage::sourceChanged || stage == Stage::startFailed)
    {
        if (code == "source_decode_failed" || code == "reference_source_decode_failed")
            return "V STOPPED / AUDIO COULD NOT BE DECODED / CHECK THE AUDIO FILE IN KIRIN OS";
        if (code == "reference_source_unavailable" || code == "source_open_failed" || code == "reference_source_open_failed")
            return "V STOPPED / SOURCE COULD NOT BE OPENED / CHECK THE LOCATION IN KIRIN OS";
        // BLIND を押した答えは BLIND の名で言う（V を押すと、名の見える普通の V が鳴ってしまう）。
        const bool blind = state.pendingAudition.blind;
        if (code == reference_audition::sourceReadBlocked)
            return blind ? "BLIND STOPPED / ALLOW THE DAW IN SYSTEM SETTINGS" : "V STOPPED / ALLOW THE DAW IN SYSTEM SETTINGS";
        if (code == reference_audition::sourceReadInterrupted)
            return blind ? "BLIND STOPPED / MACOS BLOCKED THE FILE FOR A MOMENT / PRESS BLIND AGAIN"
                         : "V STOPPED / MACOS BLOCKED THE FILE FOR A MOMENT / PRESS V AGAIN";
        if (code == "sample_rate_unsupported")
            return "V STOPPED / SOURCE RATE DIFFERS / SELECT AUDIO AT THE DAW RATE";
    }
    juce::String reason, action = "PLAY A, THEN PRESS V";
    switch (stage)
    {
        case Stage::sourceChanged:
            if (code == "source_changed" || code == "reference_source_changed")
            { reason = "REFERENCE FILE CHANGED"; action = "PREPARE V AGAIN IN KIRIN OS"; }
            else if (code == "reference_selection_unavailable" || code == "reference_version_unselected"
                || code == "reference_candidates_empty" || code == "reference_checks_empty")
            { reason = "SELECTED VERSION UNAVAILABLE"; action = "CHOOSE ANOTHER VERSION"; }
            else if (code == "reference_alignment_source_unavailable")
            { reason = "REFERENCE FILE UNAVAILABLE"; action = "CHECK THE FILE IN KIRIN OS"; }
            else if (code.startsWith ("reference_alignment_"))
                reason = "POSITION NOT CONFIRMED";
            else if (code == "reference_selection_changed")
            { reason = "SELECTED VERSION CHANGED"; action = "CHECK THE VERSION, THEN PRESS V"; }
            else if (code == "channel_layout_unsupported")
            { reason = "REFERENCE NEEDS A STEREO TRACK"; action = "USE A STEREO TRACK"; }
            else if (code == "reference_source_contract_rejected")
            { reason = "REFERENCE FORMAT NOT SUPPORTED"; action = "UPDATE KIRIN OS AND HYPHA"; }
            else if (code == "reference_source_audio_mismatch" || code == "reference_source_receipt_rejected"
                || code.startsWith ("reference_library_") || code.startsWith ("reference_manifest_")
                || code.startsWith ("reference_preset_") || code == "reference_global_preset_catalog_rejected")
            { reason = "REFERENCE DATA NOT VERIFIED"; action = "PREPARE V AGAIN IN KIRIN OS"; }
            else reason = "PLAYBACK NOT VERIFIED";
            break;
        case Stage::safetyChanged: reason = "PLAYBACK INTERRUPTED"; break;
        case Stage::sourceLevelUnavailable:
            reason = "V LEVEL NOT MEASURED"; action = "PREPARE V AGAIN IN KIRIN OS"; break;
        case Stage::startFailed:
            if (code == "reference_position_outside_source")
            { reason = "PLAYHEAD OUTSIDE VERSION"; action = "MOVE INSIDE VERSION, THEN PRESS V"; }
            else reason = "CANNOT START NOW";
            break;
        case Stage::none: case Stage::play: case Stage::checking: case Stage::level: return {};
    }
    return "V STOPPED / " + reason + " / " + action;
}

// These facts belong to the actual terminal C request, never a stale row or V/B.
inline constexpr const char* checkStoppedFileLine (bool stoppedC, std::string_view code) noexcept
{
    if (! stoppedC) return nullptr;
    if (code == "reference_source_unavailable" || code == "source_open_failed"
        || code == "reference_source_open_failed")
        return "C STOPPED / CHECK THE AUDIO FILE LOCATION IN KIRIN OS";
    if (code == reference_audition::sourceReadBlocked)
        return "C STOPPED / ALLOW THE DAW IN SYSTEM SETTINGS";
    if (code == reference_audition::sourceReadInterrupted)
        return "C STOPPED / MACOS BLOCKED THE FILE FOR A MOMENT / PRESS C AGAIN";
    if (code == "source_decode_failed" || code == "reference_source_decode_failed")
        return "C STOPPED / AUDIO FORMAT COULD NOT BE READ / CHECK THE FILE IN KIRIN OS";
    if (code == "reference_audio_read_failed")
        return "C STOPPED / AUDIO READ FAILED / CHECK THE FILE IN KIRIN OS";
    if (code == "sample_rate_unsupported")
        return "C STOPPED / USE AUDIO AT THE DAW SAMPLE RATE";
    return nullptr;
}

inline const char* checkStoppedFileLine (const State& state) noexcept
{
    using Stage = reference_audition::PendingAuditionView::Stage;
    const auto& pending = state.pendingAudition;
    return checkStoppedFileLine (pending.slot == 2
        && (pending.stage == Stage::sourceChanged || pending.stage == Stage::startFailed),
        pending.reasonCode.toRawUTF8());
}

// B uses the same failure distinctions as C, but only after B's own request stopped.
inline constexpr const char* referenceStoppedFileLine (bool stoppedB, std::string_view code) noexcept
{
    if (! stoppedB) return nullptr;
    if (code == "reference_source_unavailable" || code == "source_open_failed"
        || code == "reference_source_open_failed")
        return "B STOPPED / CHECK FILE LOCATION IN KIRIN OS";
    if (code == reference_audition::sourceReadBlocked)
        return "B STOPPED / ALLOW THE DAW IN SYSTEM SETTINGS";
    if (code == reference_audition::sourceReadInterrupted)
        return "B STOPPED / FILE WAS BLOCKED / PRESS B AGAIN";
    if (code == "source_decode_failed" || code == "reference_source_decode_failed")
        return "B STOPPED / FORMAT UNREADABLE / CHECK FILE";
    if (code == "reference_audio_read_failed")
        return "B STOPPED / AUDIO READ FAILED / CHECK FILE";
    if (code == "sample_rate_unsupported")
        return "B STOPPED / SELECT AUDIO AT THE DAW RATE";
    return nullptr;
}

inline juce::String pendingAuditionText (const State& state)
{
    if (state.pendingAudition.stage == reference_audition::PendingAuditionView::Stage::none) return {};
    // FOLLOW A の曲の外：押した役は待ち、何を待つかを言う（A のまま。A の位置が曲に入れば鳴る）。待ちでなければ段階の文。
    if (state.pendingAudition.reasonCode == "reference_follow_past_end" || state.pendingAudition.reasonCode == "reference_follow_before_start")
    {
        const bool end = state.pendingAudition.reasonCode.endsWith ("end");
        const auto role = juce::String (roleLetter (state.pendingAudition.slot));
        if (state.pendingAudition.waiting())
            return end ? "Playhead past the end of " + role + "'s song; move it back to play"
                       : "Playhead before the start of " + role + "'s song; keep playing";
        return stageLine (end ? SourceStep::pastSongEnd : SourceStep::beforeSongStart, state.pendingAudition.slot);
    }
    if (state.pendingAudition.slot == 1 && !state.pendingAudition.waiting()) return versionStoppedText (state);
    if (const auto* stoppedCheck = checkStoppedFileLine (state)) return stoppedCheck;
    using Stage = reference_audition::PendingAuditionView::Stage;
    const auto& pending = state.pendingAudition;
    if (const auto* stoppedB = referenceStoppedFileLine (pending.slot == 3
        && (pending.stage == Stage::sourceChanged || pending.stage == Stage::startFailed),
        pending.reasonCode.toRawUTF8())) return stoppedB;
    // The level-specific reason already names the next action. Selecting again cannot
    // manufacture the source level that Kirin OS has not measured.
    const bool levelMissing = pending.stage == Stage::sourceLevelUnavailable;
    return pendingAuditionHeading (state) + " / " + pendingAuditionReason (state)
        + (state.pendingAudition.waiting() || levelMissing ? "" : " / SELECT AGAIN");
}
}
