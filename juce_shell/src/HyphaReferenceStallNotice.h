#pragma once

#include "HyphaReferenceComponent.h"
#include "HyphaReferencePreparationWatch.h"
#include "HyphaReferenceStages.h"
#include "HyphaReferenceStatusModel.h"

// 準備が進まないとき（Kirin OS がファイルを確かめられない、待ちの上限を超えた）の理由と次の一手。待つ文のままにしない。
// 使うのは State にある事実だけ（Kirin OS の準備の状態・待ちの超過・押せるボタン）。音も選択も変えない（表示だけ）。
namespace hypha::reference_ui
{
struct StallNotice
{
    juce::String heading, why, next;  // 画面で訳す英語
    bool headingSaysWhy = false;      // 見出しが理由そのもの。中央の面では理由を 2 度言わない（状態の行は why を使う）
    bool shown() const noexcept { return heading.isNotEmpty(); }
};

inline bool offersOpenReference (const State& state) noexcept
{
    return state.comparisonSlot != 3 && state.action.kind == ActionKind::openReference && state.actionText == "OPEN REFERENCE";
}

// 次に準備される曲の待ちが上限を超えたら、「次に準備します」ではなく順番を待っていると言う（見出し・状態の行も同じ言葉）。
inline bool queuedTooLong (const State& state, const reference_audition::RuntimeSongPreparation& prep)
{
    return state.preparationOverdue.isNotEmpty() && prep.state == "pending" && prep.step == "queued"
        && prep.phase != "waiting" && prep.ahead == 0;
}

inline juce::String shownPreparationLine (const State& state, const reference_audition::RuntimeSongPreparation& prep)
{
    return queuedTooLong (state, prep) ? juce::String ("WAITING FOR A TURN IN KIRIN OS") : preparationLine (prep);
}

inline SourceStep stallStep (const State& state, int slot) noexcept
{
    return slot == 1 ? state.versionStep : slot == 3 ? state.referenceStep : state.checkStep;
}

inline StallNotice stallNotice (const State& state, int slot)
{
    if (slot == 2 && ! state.checkGuideRequested && state.audibleComparisonSlot != 2) return {};
    const auto letter = juce::String (roleLetter (slot));
    const bool button = offersOpenReference (state);
    const juce::String checkSong (button ? "Press OPEN REFERENCE and check the song."
                                         : "Open REFERENCE in Kirin OS and check the song.");
    const auto prep = slot == state.comparisonSlot ? state.rolePreparation : reference_audition::RuntimeSongPreparation {};
    if (preparationFailed (prep))
    {
        StallNotice notice;
        notice.heading = "Cannot " + juce::String (prep.reason == "analysis_failed" ? "analyze" : "find")
                       + " the " + letter + " file";
        notice.why = prep.reason == "source_unavailable" && prep.retry == "automatic"
            ? "Kirin OS retries once soon." : "Waiting does not fix this.";
        notice.next = button ? "Press OPEN REFERENCE and check the file."
                             : "Open REFERENCE in Kirin OS and check the file.";
        return notice;
    }
    const bool pending = state.pendingAudition.waiting();
    if (state.preparationOverdue.isEmpty() || slot != (pending ? state.pendingAudition.slot : state.comparisonSlot))
        return {};
    const auto step = stallStep (state, slot);
    if (! pending && kindOf (step) != StatusKind::waiting && step != SourceStep::noMatchingPassage) return {};
    // 中央の面の小さい大きさは見出しだけが読める。分かっている理由は見出しで言い、言えないときだけ「まだ」と言う。
    StallNotice notice;
    notice.heading = letter + " is still not ready";
    const auto headline = [&notice] (const juce::String& text) { notice.heading = text; notice.headingSaysWhy = true; };
    if (pending && state.pendingAudition.stage == reference_audition::PendingAuditionView::Stage::level)
    {
        headline ("Still measuring A's level");
        notice.why = "The level of A for MATCH is still being measured";
        notice.next = "Keep the DAW playing.";
    }
    else if (const auto line = shownPreparationLine (state, prep); line.isNotEmpty())
    {
        if (line == "WAITING FOR A TURN IN KIRIN OS") headline (letter + " is waiting for its turn");
        notice.why = line;
        notice.next = checkSong;
    }
    else if (state.preparationOverdue.contains (" / "))  // 段階の表と押した後の上限の文は、理由と直し方を持つ
    {
        notice.why = state.preparationOverdue.upToFirstOccurrenceOf (" / ", false, false);
        notice.next = state.preparationOverdue.fromFirstOccurrenceOf (" / ", false, false);
    }
    else if (step == SourceStep::waitingForKirinOs)
    {
        headline ("No reply from Kirin OS");
        notice.why = "Kirin OS has not replied";
        notice.next = button ? "Press OPEN REFERENCE." : "Open Kirin OS and keep it open.";
    }
    else if (step == SourceStep::loadingAudio || (pending && state.pendingAudition.reasonCode == "reference_page_wait_slow"))
    {
        headline ("Audio not loaded yet");
        notice.why = "The audio at the playhead has not loaded";
        notice.next = "Keep the DAW playing, then check the file in Kirin OS.";
    }
    else if (step == SourceStep::verifyingSource
             || (pending && state.pendingAudition.reasonCode == "reference_source_revalidating"))
    {
        headline ("Still checking the file");
        notice.why = "The audio file is still being checked";
        notice.next = checkSong;
    }
    else
    {
        if (slot == 2 && ! state.osOnline)
        {
            headline ("Cannot confirm Kirin OS");
            notice.why = "Kirin OS connection not confirmed";
            notice.next = "Open Kirin OS and keep it open.";
        }
        else
        {
            headline ("No song information for " + letter);
            notice.why = slot == 2 ? "Song information not received" : "No news about this song from Kirin OS";
            notice.next = checkSong;
        }
    }
    return notice;
}

// 状態の行：待ちの超過が「確認中」だけのときは、中央の面と同じ理由を言う。
inline juce::String overdueStatus (const State& state, const juce::String& overdue, int slot)
{
    if (overdue != "CHECKING") return overdue;
    const auto notice = stallNotice (state, slot);
    return notice.shown() ? notice.why : overdue;
}

// B の画面の状態の行は、理由と次の一手を言うあいだ足元（狭い）に置かない。
inline bool rolePreparationSpeaks (const State& state)
{
    if (! state.separateComparisons || state.comparisonSlot != 3) return false;
    if (preparationFailed (state.rolePreparation)) return true;
    const auto step = state.referenceStep;
    return step != SourceStep::ready && step != SourceStep::playDaw && preparationLine (state.rolePreparation).isNotEmpty();
}
}
