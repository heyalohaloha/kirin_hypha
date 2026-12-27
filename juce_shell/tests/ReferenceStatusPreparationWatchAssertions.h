#pragma once

#include "ReferenceGuideContractTest.h"
#include "ReferenceRequestFailureLineTest.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaReferencePreparationWatch.h"
#include "../src/HyphaReferenceStages.h"
#include "../src/HyphaReferenceStatusModel.h"

namespace hypha::tests
{
inline void verifyReferenceStatusPreparationWatch()
{
    using namespace reference_guide_contract;
    using reference_ui::StatusKind;
    using Step = reference_ui::SourceStep;
    // 準備が長引いても待機として表示し、段階・役が変われば数え直す。
    reference_ui::PreparationWatch watch;
    require (watch.observe (2, Step::preparing, false, true, true, 100.0).isEmpty()
                 && watch.observe (2, Step::preparing, false, true, true, 109.0).isEmpty()
                 && watch.observe (2, Step::preparing, false, true, true, 110.5) == "CHECKING",
             "preparing over 10 s remains checking");
    require (watch.observe (2, Step::loadingAudio, false, true, true, 111.0).isEmpty(), "a new step starts a new count");
    require (watch.observe (3, Step::loadingAudio, false, true, true, 125.0).isEmpty(), "another role starts a new count");
    reference_ui::PreparationWatch pagesWatch;
    require (pagesWatch.observe (1, Step::loadingAudio, false, true, true, 100.0).isEmpty()
                 && pagesWatch.observe (1, Step::loadingAudio, false, true, true, 102.999).isEmpty(),
             "page recovery text stays hidden before three seconds");
    const auto slowPageReason = pagesWatch.observe (1, Step::loadingAudio, false, true, true, 103.0);
    require (slowPageReason == "CHECKING"
                 && pagesWatch.observe (1, Step::loadingAudio, false, true, true, 103.001) == slowPageReason,
             "the three-second boundary shows checking without cancelling");
    auto slowPages = named ("ready");
    slowPages.bSelected = false;
    slowPages.separateComparisons = true;
    slowPages.pendingAudition = { 1, reference_audition::PendingAuditionView::Stage::checking, "reference_page_wait_slow" };
    slowPages.preparationOverdue = slowPageReason;
    const auto slowLine = reference_ui::referenceStatusLine (slowPages);
    require (slowLine.kind == StatusKind::waiting && slowLine.text.contains ("The audio at the playhead has not loaded"),
             "slow I/O remains a selected wait, not a stopped audition");
    slowPages.pendingAudition = { 1, reference_audition::PendingAuditionView::Stage::startFailed, "reference_position_outside_source" };
    require (reference_ui::referenceStatusLine (slowPages).text.contains ("MOVE INSIDE VERSION, THEN PRESS V"),
             "an out-of-range stop shows a way back");
    slowPages.pendingAudition = { 1, reference_audition::PendingAuditionView::Stage::sourceChanged, "reference_audio_read_failed" };
    require (reference_ui::referenceStatusLine (slowPages).text.contains ("AUDIO READ FAILED"),
             "decoder failure is distinct from a slow read");
    for (double now = 200.0; now <= 260.0; now += 0.5)  // 位置合わせ：再生していない間は数えない
        require (watch.observe (1, Step::aligning, false, true, now > 230.0, now).isEmpty(),
                 "aligning counts only the time the DAW plays");
    // 30 秒再生しても合わないときは、黙って待たせず 1.1.53 の文で何が起きているかと直し方を言う（待ちは続ける）。
    require (watch.observe (1, Step::aligning, false, true, true, 261.0) == "NO MATCH IN 30 s OF PLAY / CHOOSE THE VERSION AGAIN",
             "30 s of play without a match says so and what to do");
    // 合わない音では 4 秒の録りごとに「一致未確認」と「位置合わせ中」が入れ替わる。段が入れ替わっても再生 30 秒の
    // 数えは続き、超えたらどちらの段でも同じ文を出したまま待つ（2026-10-31 Mac REAPER V3：案内が一度も出なかった）。
    {
        reference_ui::PreparationWatch alternating;
        for (double now = 0.0; now <= 29.0; now += 0.5)
            require (alternating.observe (1, static_cast<int> (now) % 8 < 6 ? Step::aligning : Step::noMatchingPassage,
                                          false, true, true, now).isEmpty(),
                     "under 30 s of play neither step is overdue");
        for (double now = 29.5; now <= 30.0; now += 0.5) alternating.observe (1, Step::aligning, false, true, true, now);
        require (alternating.observe (1, Step::noMatchingPassage, false, true, true, 30.5)
                     == "NO MATCH IN 30 s OF PLAY / CHOOSE THE VERSION AGAIN",
                 "a transient no-match does not restart the 30 s count");
        require (alternating.observe (1, Step::aligning, false, true, true, 31.0)
                     == "NO MATCH IN 30 s OF PLAY / CHOOSE THE VERSION AGAIN",
                 "the alignment overdue stays while the steps keep alternating");
        auto flipped = named ("ready");
        flipped.separateComparisons = true;
        flipped.comparisonSlot = 1;
        flipped.versionStep = Step::noMatchingPassage;
        flipped.preparationOverdue = reference_ui::stageOf (Step::aligning).overdue;
        const auto flippedLine = reference_ui::referenceStatusLine (flipped);
        require (flippedLine.kind == StatusKind::waiting
                     && flippedLine.text == "V: NO MATCH IN 30 s OF PLAY / CHOOSE THE VERSION AGAIN",
                 "the status line keeps the overdue text during the no-match step instead of flipping");
    }
    require (watch.observe (2, Step::waitingForKirinOs, false, false, false, 300.0).isEmpty()
                 && watch.observe (2, Step::waitingForKirinOs, false, false, false, 320.0).isEmpty()
                 && watch.observe (2, Step::waitingForKirinOs, false, true, false, 326.0).isEmpty()
                 && watch.observe (2, Step::waitingForKirinOs, false, true, false, 331.5) == "CHECKING",
             "an open Kirin OS without a publication reports publication wait, not application failure");
    // MATCH に使う A の音量：B・V は再生 10 秒ぶん、C は A の直近が Cue の長さ（最長 30 秒）たまるまで待つので 35 秒ぶん。
    for (double now = 500.0; now <= 520.0; now += 0.5)
        require (watch.observe (2, Step::ready, true, true, true, now).isEmpty(), "C waits for up to 30 s of A");
    for (double now = 520.5; now < 535.5; now += 0.5) watch.observe (2, Step::ready, true, true, true, now);
    require (watch.observe (2, Step::ready, true, true, true, 536.0) == "CHECKING",
             "C's A level is overdue after 35 s of play");
    for (double now = 600.0; now <= 610.0; now += 0.5) watch.observe (1, Step::ready, true, true, true, now);
    require (watch.observe (1, Step::ready, true, true, true, 610.5) == "CHECKING",
             "V's A level is overdue after 10 s of play");
    require (watch.observe (2, Step::playDaw, false, true, false, 400.0).isEmpty()
                 && watch.observe (2, Step::playDaw, false, true, false, 900.0).isEmpty(),
             "waiting for the user's own action has no time limit");
    for (const auto* reason : { "CHECKING", "NO MATCH IN 30 s OF PLAY / CHOOSE THE VERSION AGAIN" })
        require (i18n::translate (juce::String ("V: ") + reason, i18n::Language::japanese) != juce::String ("V: ") + reason
                     && ! i18n::translate (juce::String ("V: ") + reason, i18n::Language::japanese).containsIgnoreCase ("NOT"),
                 "every overdue text reads in Japanese");
    auto overdue = named ("ready");
    overdue.separateComparisons = true;
    overdue.comparisonSlot = 1;
    overdue.versionStep = Step::aligning;
    overdue.preparationOverdue = "CHECKING";
    const auto overdueLine = reference_ui::referenceStatusLine (overdue);
    require (overdueLine.kind == StatusKind::waiting && overdueLine.text == "V: No news about this song from Kirin OS",
             "an overdue wait names the same reason as the page");
    // 位置合わせの 30 秒超え：段階の表の文を状態の行に出し、段は待機のまま（選び直し無しで、合えば鳴る）。
    overdue.preparationOverdue = reference_ui::stageOf (Step::aligning).overdue;
    const auto alignmentOverdue = reference_ui::referenceStatusLine (overdue);
    require (alignmentOverdue.kind == StatusKind::waiting
                 && alignmentOverdue.text == "V: NO MATCH IN 30 s OF PLAY / CHOOSE THE VERSION AGAIN",
             "an overdue alignment says what happened and what to do, and keeps waiting");
    overdue.preparationOverdue = "CHECKING";
    verifyKirinOsRequestFailureStaysVisible (overdue);
}
}
