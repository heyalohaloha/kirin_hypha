#pragma once

// 状態の帯。全ての段階が 聴ける／準備中／できない のどれか 1 つに入り、準備中とできないには進め方か
// 直し方が 1 つ書いてある。聴いているあいだは合わせ方（追従・固定・上限で保持・原音量）を言う。
#include "ReferenceGuideContractTest.h"
#include "ReferencePlaybackWaitTextTest.h"
#include "ReferenceRequestFailureLineTest.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaReferenceStatusModel.h"
#include "../src/HyphaReferencePreparationWatch.h"
#include "../src/HyphaReferenceRuntimeView.h"
#include "../src/HyphaReferenceStages.h"
#include "../src/HyphaReferenceRuntimeStatus.h"
#include "../src/HyphaReferenceNotices.h"

namespace hypha::tests
{
inline void verifyReferenceStatusLine()
{
    using namespace reference_guide_contract;
    reference_playback_wait_text_test::verify (named ("ready"));
    using reference_ui::StatusKind;
    using Step = reference_ui::SourceStep;
    for (auto value = static_cast<int> (Step::ready); value <= static_cast<int> (Step::attention); ++value)
    {
        const auto step = static_cast<Step> (value);
        const auto kind = reference_ui::kindOf (step);
        const auto text = reference_ui::stepText (step);
        require ((step == Step::ready) == (kind == StatusKind::ready),
                 "only a ready step reads as audible: " + text);
        require (step == Step::ready || (text.isNotEmpty() && text != "Ready"
                                         && i18n::translate (text, i18n::Language::japanese) != text),
                 "every waiting or unavailable step says one way forward, in both languages: " + text);
    }
    require (reference_ui::statusColour (StatusKind::ready) != reference_ui::statusColour (StatusKind::waiting)
                 && reference_ui::statusColour (StatusKind::waiting) != reference_ui::statusColour (StatusKind::unable),
             "the three kinds have three colours");

    // 聴いているとき：どの役を、どう合わせて聴いているか。
    using Tracking = reference_audition::TrackingState;
    auto playing = named ("ready");
    playing.bSelected = true;
    playing.separateComparisons = true;
    const auto pre = juce::String (juce::CharPointer_UTF8 ("  /  PRE \xce\x94 PAUSED"));
    for (const auto& [slot, tracking, original, expected] : {
             std::tuple { 1, Tracking::following, false, "V FOLLOWING A (LAST 10 s)" },
             std::tuple { 2, Tracking::fixed, false, "C MATCHED AND FIXED" },
             std::tuple { 2, Tracking::none, true, "C ORIGINAL LEVEL" } })
    {
        playing.comparisonSlot = playing.audibleComparisonSlot = slot;
        playing.tracking = tracking;
        playing.originalAudition = original;
        const auto line = reference_ui::referenceStatusLine (playing);
        require (line.kind == StatusKind::ready && line.text == juce::String (expected) + pre,
                 "an audible role says how its level is held: " + line.text);
        const auto japanese = i18n::translate (line.text, i18n::Language::japanese);
        require (japanese != line.text, "the audible line reads in Japanese: " + line.text);
        if (tracking == Tracking::following)
            require (japanese.startsWith (juce::String::fromUTF8 (u8"V音量をAに合わせ中 ／ 直近10秒")),
                     "the compact wording keeps the audible role, loudness, A, 10 seconds and continuing match");
    }
    // C65W: V stays selected after a rejected source, but A is what is heard.
    {
        auto rejected = playing;
        rejected.comparisonSlot = rejected.audibleComparisonSlot = 1;
        rejected.audibleHeard = false;
        for (const auto step : { Step::sourceChanged, Step::sourceFormatChanged, Step::sourceUnopenable })
        {
            rejected.versionStep = step;
            const auto line = reference_ui::referenceStatusLine (rejected);
            require (line.kind == StatusKind::unable && line.text == reference_ui::stageLine (step, 1)
                         && reference_ui::versionSourceShowsLiveA (rejected)
                         && ! reference_ui::versionAuditionHeard (rejected),
                     "a rejected V source explains the failure, shows A, and has no V audition badge");
        }
        rejected.versionStep = Step::ready;
        require (! reference_ui::versionSourceShowsLiveA (rejected)
                     && ! reference_ui::versionAuditionHeard (rejected),
                 "ordinary waiting retains the selected underline without claiming audible V");
        rejected.audibleHeard = true;
        require (reference_ui::versionAuditionHeard (rejected), "heard V retains the badge");
    }
    for (const int slot : { 1, 3 })
        for (const double residual : { -2.0, -0.5, 0.0, 0.5, 2.0 })
        {
            auto limited = playing;
            limited.comparisonSlot = limited.audibleComparisonSlot = slot; limited.originalAudition = false;
            limited.tracking = Tracking::following; limited.rangeShortfallDb = residual;
            const auto text = reference_ui::referenceStatusLine (limited).text;
            require (text.contains ("LEVEL MATCH LIMIT") == (std::abs (residual) > 0.5),
                     "only a residual outside tolerance shows the range limit tag");
            if (std::abs (residual) > 0.5)
            {
                const auto role = juce::String (reference_ui::roleLetter (slot));
                const auto signedJapanese = juce::String::fromUTF8 (residual > 0
                    ? u8"の音量はAより2.0 dB小さい（調整上限）"
                    : u8"の音量はAより2.0 dB大きい（調整上限）");
                require (text.startsWith (role + " 2.0 dB")
                             && text.contains (residual > 0 ? "UNDER A" : "OVER A")
                             && i18n::translate (text, i18n::Language::japanese).startsWith (role + signedJapanese),
                         "both roles report the signed residual first in both languages");
            }
        }
    // 2026-11-11：B・C は A の位置を追わず Kirin OS の決めた区間を繰り返す。何を鳴らしているか（区間とループ）を先に、
    // 音量の合わせ方をその後に言う（区間が役の名前を言う）。区間が分からなければ今までどおり役の名前で言う。
    {
        auto c = playing;
        c.audibleComparisonSlot = 2; c.tracking = Tracking::following; c.originalAudition = false;
        c.cuePart = reference_audition::CuePart::chorus; c.cueStartSeconds = 173.0; c.cueEndSeconds = 187.0; c.cueLoops = true;
        const auto line = reference_ui::referenceStatusLine (c).text;
        const auto japanese = i18n::translate (line, i18n::Language::japanese);
        require (line == "C CHORUS 2:53-3:07 LOOP  /  LEVEL FOLLOWS A (LAST 10 s)" + pre
                     && japanese.contains (juce::String::fromUTF8 (u8"Cサビ 2:53-3:07 繰り返し"))
                     && japanese.contains (juce::String::fromUTF8 (u8"音量をAに合わせ中  ／  直近10秒")),
                 "C names its looped section, then how its level is held, in both languages: " + line + " / " + japanese);
        auto b = playing;
        b.comparisonSlot = b.audibleComparisonSlot = 3; b.tracking = Tracking::following; b.originalAudition = false; b.rangeShortfallDb = 2.0;
        b.songs = { { "s1", "Song" } }; b.songId = "s1"; b.referenceWraps = true;
        b.songFacts.resize (1); b.songFacts[0].part = reference_audition::CuePart::cue;
        b.songFacts[0].partStartSeconds = 10.0; b.songFacts[0].partEndSeconds = 25.0;
        const auto bLine = reference_ui::referenceStatusLine (b).text;
        const auto bJapanese = i18n::translate (bLine, i18n::Language::japanese);
        require (bLine == "B CUE 0:10-0:25 LOOP  /  2.0 dB UNDER A (LEVEL MATCH LIMIT)" + pre
                     && bJapanese.contains (juce::String::fromUTF8 (u8"BのCue 0:10-0:25 繰り返し"))
                     && bJapanese.contains (juce::String::fromUTF8 (u8"音量がAより2.0 dB小さい（調整上限）")) && ! bJapanese.contains ("%"),
                 "B names the section of the song that plays, and a follow limit without repeating the role: " + bLine + " / " + bJapanese);
        b.referenceWraps = false; b.rangeShortfallDb = 0.0; b.originalAudition = true;
        require (reference_ui::referenceStatusLine (b).text == "B CUE 0:10-0:25  /  ORIGINAL LEVEL" + pre,
                 "LOOP only when the Cue repeats");
    }
    // 2026-11-11：見ている画面と鳴っている役が違えば先に言う。選んだ役の音が届かず A が鳴っている間は、聴けるの札を
    // 出さず読み込みを言う（その間は A が鳴っていると言う）。
    {
        auto other = playing;
        other.comparisonSlot = 2; other.audibleComparisonSlot = 1; other.tracking = Tracking::following; other.originalAudition = false;
        other.audibleHeard = true;
        const auto line = reference_ui::referenceStatusLine (other).text;
        const auto japanese = i18n::translate (line, i18n::Language::japanese);
        require (line == juce::String::fromUTF8 (u8"C PAGE · V PLAYING  /  V FOLLOWING A (LAST 10 s)") + pre
                     && japanese.contains (juce::String::fromUTF8 (u8"Cの画面")) && japanese.contains (juce::String::fromUTF8 (u8"Vを再生中")),
                 "a page other than the role that sounds says both, in both languages: " + line + " / " + japanese);
        other.status = "LOADING V AT PLAYHEAD / KEEP PLAYING"; other.audibleHeard = false;
        const auto starved = reference_ui::referenceStatusLine (other);
        require (starved.kind == StatusKind::waiting
                     && starved.text == juce::String::fromUTF8 (u8"C PAGE · A PLAYING  /  LOADING V AT PLAYHEAD / KEEP PLAYING"),
                 "while V's audio has not arrived and A is heard, the line says loading, not V's level: " + starved.text);
        other.comparisonSlot = 1;
        require (reference_ui::referenceStatusLine (other).text == "LOADING V AT PLAYHEAD / KEEP PLAYING",
                 "on V's own page the starved V says loading");
    }
    // 2026-11-11：Kirin OS の公開が鳴っていた区間を変えた・外したので A に戻した時は、その理由と次の一手を言う。
    {
        auto returned = named ("ready");
        returned.separateComparisons = true; returned.comparisonSlot = 3; returned.referenceStep = Step::ready;
        returned.publicationReturn = 1;
        auto line = reference_ui::referenceStatusLine (returned);
        auto japanese = i18n::translate (line.text, i18n::Language::japanese);
        require (line.text == "B: KIRIN OS CHANGED THE SECTION / PRESS B TO HEAR IT"
                     && japanese == juce::String::fromUTF8 (u8"B：Kirin OSで区間が変わりました ／ Bを押すと聴けます"),
                 "a section Kirin OS changed says why A plays and how to hear it: " + line.text + " / " + japanese);
        returned.comparisonSlot = 2; returned.checkStep = Step::chooseSource; returned.publicationReturn = 2;
        line = reference_ui::referenceStatusLine (returned);
        japanese = i18n::translate (line.text, i18n::Language::japanese);
        require (line.text == "C: REMOVED IN KIRIN OS / CHOOSE AGAIN"
                     && japanese == juce::String::fromUTF8 (u8"C：Kirin OSで外されました ／ 選び直す"),
                 "a song or section Kirin OS removed says so: " + line.text + " / " + japanese);
        returned.comparisonSlot = 1; returned.publicationReturn = 1;
        require (reference_ui::referenceStatusLine (returned).text.startsWith ("V: KIRIN OS CHANGED THE VERSION"),
                 "V says its Version changed");
        returned.publicationReturn = 0;
        require (! reference_ui::referenceStatusLine (returned).text.contains ("KIRIN OS CHANGED"), "nothing returned, nothing said");
        // 変えた後の音が鳴らせない（開けない）なら「押せば聴ける」と言わず、理由と直し方を言う。
        returned.comparisonSlot = 3; returned.referenceStep = Step::sourceUnopenable; returned.publicationReturn = 1;
        line = reference_ui::referenceStatusLine (returned);
        require (! line.text.contains ("TO HEAR IT") && line.text.contains ("SOURCE COULD NOT BE OPENED"),
                 "a changed section that cannot play gives the reason, not PRESS B: " + line.text);
        returned.referenceStep = Step::ready;
    }
    // 2026-11-11：Kirin OS の新しい公開を読めず前のまま、または曲を外したことは、B の画面の状態の行でも言う。
    {
        auto issue = named ("ready");
        issue.separateComparisons = true; issue.comparisonSlot = 3; issue.referenceStep = Step::ready;
        issue.publicationIssue = reference_ui::runtime_view::rejectedStatus ("reference_library_revision_conflict");
        auto line = reference_ui::referenceStatusLine (issue);
        require (line.kind == StatusKind::unable && line.text == "REFERENCE PUBLICATION INVALID / PUBLISH AGAIN IN KIRIN OS"
                     && i18n::translate (line.text, i18n::Language::japanese) != line.text,
                 "a publication Hypha did not read is said on the B page: " + line.text);
        // 外した曲（manifest・sets.json から。ReferenceRuntimePresetOptions.h が両方を librarySkipped に入れる）。
        issue.publicationIssue = reference_ui::notice::librarySkipped ({ { "Song A", false } });
        line = reference_ui::referenceStatusLine (issue);
        require (line.text == "\"Song A\" was not read. Prepare it again in Kirin OS."
                     && i18n::translate (line.text, i18n::Language::japanese).contains ("Song A")
                     && i18n::translate (line.text, i18n::Language::japanese) != line.text,
                 "a song dropped from a Reference set is named on the B page: " + line.text);
        issue.comparisonSlot = 2; issue.checkStep = Step::ready;
        require (! reference_ui::referenceStatusLine (issue).text.contains ("Song A"), "the C page does not take B's notice");
        // B を鳴らしている間も（前の公開で鳴らし続ける）、B の画面は理由を言い続ける。
        issue.comparisonSlot = issue.audibleComparisonSlot = 3; issue.bSelected = issue.audibleHeard = true;
        issue.tracking = Tracking::fixed;
        line = reference_ui::referenceStatusLine (issue);
        require (line.kind == StatusKind::ready && line.text.contains ("\"Song A\" was not read"),
                 "the B page keeps the publication notice while B plays: " + line.text);
        // 状態の文（「A / B」で 1 文）を足した行も、その文のまま日本語になる（区切りで分けて英語に残さない）。
        issue.publicationIssue = reference_ui::runtime_view::rejectedStatus ("reference_library_revision_conflict");
        line = reference_ui::referenceStatusLine (issue);
        const auto issueJapanese = i18n::translate (line.text, i18n::Language::japanese);
        require (line.text.contains ("REFERENCE PUBLICATION INVALID / PUBLISH AGAIN IN KIRIN OS")
                     && issueJapanese.contains (i18n::translate ("REFERENCE PUBLICATION INVALID / PUBLISH AGAIN IN KIRIN OS",
                                                                 i18n::Language::japanese))
                     && ! issueJapanese.contains ("PUBLICATION"),
                 "the publication notice on the B page reads as one Japanese sentence: " + issueJapanese);
        // つないで探すのは型の無い 1 文だけ。「A %1 / %2 S」の型が別々の 2 つ（グラフの凡例）を取らない。
        const auto ja = [] (const char* text) { return i18n::translate (text, i18n::Language::japanese); };
        const auto legend = ja ("A LAST 18 s / C LOUDEST 30 s / TARGET RANGE");
        require (legend == ja ("A LAST 18 s") + juce::String::fromUTF8 (u8" ／ ") + ja ("C LOUDEST 30 s")
                               + juce::String::fromUTF8 (u8" ／ ") + ja ("TARGET RANGE")
                     && ! legend.contains ("LAST"),
                 "separate legend facts keep their own translations: " + legend);
    }
    // 2026-10-03（R-12）：承認して A を下げて鳴らしているあいだは、下げている量も言う。
    playing.comparisonSlot = playing.audibleComparisonSlot = 3;
    playing.tracking = Tracking::following;
    playing.originalAudition = false;
    playing.heldAttenuationDb = -8.04;
    const auto lowered = reference_ui::referenceStatusLine (playing);
    require (lowered.kind == StatusKind::ready && lowered.text == "B FOLLOWING A (LAST 10 s)  /  A LOWERED 8.0 dB" + pre
                 && i18n::translate (lowered.text, i18n::Language::japanese).contains (juce::CharPointer_UTF8 ("A\xe3\x82\x92" "8.0 dB")),
             "a held attenuation is named while a role plays, in both languages: " + lowered.text);
    // 2026-10-05（300%）：足元の RETURN（+x dB）が下げた量を言っているときは、状態の文では言わない。
    require (reference_ui::referenceStatusLine (playing, true).text == "B FOLLOWING A (LAST 10 s)" + pre,
             "with RETURN in the footer the line does not say the held attenuation twice");
    // A との差（上限で届かない量）は下げた量より先（入りきらなければ後ろの区切りから省く）。
    {
        auto both = playing;
        both.peakShortfallDb = 0.3;
        require (reference_ui::referenceStatusLine (both).text
                     == "B FOLLOWING A (LAST 10 s)  /  0.3 dB UNDER A (PEAK LIMIT)  /  A LOWERED 8.0 dB" + pre,
                 "the line keeps its parts in order of importance");
    }
    playing.heldAttenuationDb = 0.0;
    // A に戻しても A は下がったまま：「A は今の音のまま」と言わず、下げた量を言う（2026-10-04）。
    auto heldReady = named ("ready");
    heldReady.separateComparisons = true;
    heldReady.comparisonSlot = 2;
    heldReady.checkStep = reference_ui::SourceStep::ready;
    heldReady.status = "READY / A REMAINS LIVE";
    heldReady.heldAttenuationDb = -7.24;
    const auto heldLine = reference_ui::referenceStatusLine (heldReady);
    require (heldLine.text == juce::String::fromUTF8 (u8"C PAGE · A LOWERED 7.2 dB / PRESS C")
                 && i18n::translate (heldLine.text, i18n::Language::japanese).contains (juce::CharPointer_UTF8 ("A\xe3\x82\x92" "7.2 dB")),
             "A lowered after a role still says how far, in both languages: " + heldLine.text);
    require (reference_ui::referenceStatusLine (heldReady, true).text == juce::String::fromUTF8 (u8"C PAGE · A PLAYING / PRESS C"),
             "with RETURN in the footer a held A is not said again");
    // 上限で届かない役は鳴ったまま、足りない量を言う。直し方はボタンが言う（2 度言うと 300% の足元で両方切れた）。
    auto offered = named ("ready");
    offered.separateComparisons = true;
    offered.comparisonSlot = offered.audibleComparisonSlot = 3;
    offered.bSelected = true;
    offered.tracking = Tracking::following;
    offered.peakShortfallDb = 7.0;
    offered.action = { reference_ui::ActionKind::lowerAAndPlay, { 3, -8.0, "b-song", 1, 1 } };
    const auto offerLine = reference_ui::referenceStatusLine (offered);
    require (offerLine.kind == StatusKind::ready && offerLine.text.contains ("7.0 dB UNDER A")
                 && i18n::translate ("LOWER A 8.0 dB", i18n::Language::japanese) != "LOWER A 8.0 dB",
             "a role short of A keeps playing, says how far short, and its button says the fix: " + offerLine.text);

    offered.rangeShortfallDb = 9.0;
    require (reference_ui::referenceStatusLine (offered).text == "9.0 dB UNDER A",
             "when both limits apply the compact approval line reports the actual remaining difference");

    // 2026-10-04：上限で 0.5 dB 以下だけ届かず、上限まで上げて鳴らしているときは、その量を言う。
    {
        auto under = playing;
        under.peakShortfallDb = 0.3;
        const auto line = reference_ui::referenceStatusLine (under).text;
        const auto japanese = i18n::translate (line, i18n::Language::japanese);
        require (line.contains ("0.3 dB UNDER A (PEAK LIMIT)")
                     && japanese.contains (juce::String::fromUTF8 (u8"音量はAより0.3 dB小・ピーク上限")),
                 "a role played at the ceiling short of A says by how much, in both languages: " + line + " / " + japanese);
        under.peakShortfallDb = 0.0;
        const auto matched = reference_ui::referenceStatusLine (under).text;
        require (! matched.contains ("UNDER A")
                     && ! i18n::translate (matched, i18n::Language::japanese).contains (juce::String::fromUTF8 (u8"ピーク上限")),
                 "a full match says nothing about it in either language");
    }
    // gain の読みは鳴っている役の値だけ（合わせ方は状態の文が言う。2 度言うと状態の文が切れる）。下げた A は足す。
    playing.originalAudition = false;
    playing.audibleComparisonSlot = 1;
    playing.appliedGainDb = 4.0;
    playing.heldAttenuationDb = -2.5;
    for (const auto tracking : { Tracking::following, Tracking::fixed })
    {
        playing.tracking = tracking;
        require (reference_ui::gainReadout (playing) == "V +1.5 dB", "the gain readout is the playing role's gain only");
    }
    playing.gainLimited = true;
    require (reference_ui::gainReadout (playing) == "V +1.5 dB  /  MATCH UNAVAILABLE"
                 && i18n::translate (reference_ui::gainReadout (playing), i18n::Language::japanese).contains (juce::String::fromUTF8 (u8"MATCH不可")),
             "a gain that cannot match says so");
    playing.gainLimited = false;
    playing.heldAttenuationDb = 0.0;

    // 待っている切替は準備中、止まった切替はできない（選び直すのが直し方）。
    using Stage = reference_audition::PendingAuditionView::Stage;
    auto pending = named ("ready");
    pending.separateComparisons = true;
    pending.pendingAudition.slot = 3;
    pending.pendingAudition.stage = Stage::play;
    auto line = reference_ui::referenceStatusLine (pending);
    require (line.kind == StatusKind::waiting && line.text == "B WAIT / PLAY DAW", "a queued B waits for the DAW");
    pending.pendingAudition.stage = Stage::startFailed;
    line = reference_ui::referenceStatusLine (pending);
    require (line.kind == StatusKind::unable && line.text.endsWith ("SELECT AGAIN"),
             "a stopped switch says to select again");

    // B の画面で REFERENCE SET が無い：Kirin OS で REFERENCE SET を出すのが直し方。B の段階は Kirin OS からの届き方と B セットも含む。
    reference_audition::Snapshot library;
    library.libraryReceived = library.osOnline = true;
    require (reference_ui::runtime_view::referenceStep (library, library, true) == Step::rankSet,
             "a library without a B set for Hypha is its own stage");
    auto noSet = named ("ready");
    noSet.separateComparisons = true;
    noSet.libraryReceived = true;
    noSet.comparisonSlot = 3;
    noSet.songSets.clear();
    noSet.referenceStep = Step::rankSet;
    line = reference_ui::referenceStatusLine (noSet);
    require (line.kind == StatusKind::unable && line.text == "NO REFERENCE SET FOR HYPHA / RANK A REFERENCE SET FOR HYPHA IN KIRIN OS",
             "a B page with no B set says how to make one: " + line.text);
    // REFERENCE SET を出しているのに sets.json を形ごと読めないときは、出し方ではなく更新を言う。
    library.songSetsIssue = "reference_library_sets_rejected";
    require (reference_ui::runtime_view::referenceStep (library, library, true) == Step::setsNotRead,
             "sets Hypha could not read are not mistaken for missing ones");
    noSet.referenceStep = Step::setsNotRead;
    line = reference_ui::referenceStatusLine (noSet);
    require (line.kind == StatusKind::unable && line.text == "REFERENCE SETS NOT READ / UPDATE KIRIN OS AND HYPHA",
             "a B set Hypha could not read says to update: " + line.text);
    // Kirin OS からまだ届いていない B：開いていれば待ち（上限あり）、閉じていれば開くのが直し方（INV-S48。2026-10-06：
    // B のページだけ、いつも「できない」と言っていた）。
    library.libraryReceived = false;
    require (reference_ui::runtime_view::referenceStep (library, library, true) == Step::waitingForKirinOs
                 && reference_ui::kindOf (Step::waitingForKirinOs) == StatusKind::waiting,
             "B waits for Kirin OS while it is open");
    library.osOnline = false;
    require (reference_ui::runtime_view::referenceStep (library, library, true) == Step::openKirinOs
                 && reference_ui::kindOf (Step::openKirinOs) == StatusKind::unable,
             "B says to open Kirin OS while it is closed");

    // 見ている役の曲を Kirin OS が準備しているあいだは、Kirin OS の言う理由と進み具合。確かめられない
    // 曲は「できない」と直し方。聴ける曲・Kirin OS から届いていない曲は今までどおり。
    {
        auto preparing = noSet;
        preparing.songSetsIssue.clear();
        preparing.songSets = { { "set-1", "Mastering refs   1 / 1" } };
        preparing.referenceStep = Step::preparing;
        preparing.rolePreparation = { "pending", "queued", {}, {}, "working", 2 };
        line = reference_ui::referenceStatusLine (preparing);
        // 日本語は中の文まで訳す（「B：KIRIN OS PREPARES 2 SONGS FIRST」と英語のまま出ていた。2026-10-06）。
        require (line.kind == StatusKind::waiting && line.text == "B: KIRIN OS PREPARES 2 SONGS FIRST"
                     && i18n::translate (line.text, i18n::Language::japanese)
                            == juce::String (juce::CharPointer_UTF8 ("B\xef\xbc\x9a" "Kirin OS\xe3\x81\x8c\xe5\x85\x88\xe3\x81\xab"
                                                                     "2\xe6\x9b\xb2\xe3\x82\x92\xe6\xba\x96\xe5\x82\x99\xe3\x81\x97"
                                                                     "\xe3\x81\xa6\xe3\x81\x84\xe3\x81\xbe\xe3\x81\x99")),
                 "a song Kirin OS is preparing says how many come first, in Japanese too");
        preparing.rolePreparation = { "pending", {}, "source_unavailable", "manual", "idle", 0 };
        line = reference_ui::referenceStatusLine (preparing);
        require (line.kind == StatusKind::unable && line.text == "B: KIRIN OS CANNOT FIND THE FILE / RETRY IN KIRIN OS"
                     && ! i18n::translate (line.text, i18n::Language::japanese).contains ("FILE")
                     && ! i18n::translate (line.text, i18n::Language::japanese).contains ("RETRY"),
                 "a song Kirin OS cannot find says so with its fix, in Japanese too");
        preparing.referenceStep = Step::ready;
        require (reference_ui::referenceStatusLine (preparing).kind == StatusKind::unable,
                 "a ready marker cannot hide an explicit source failure");
        preparing.rolePreparation = {};
        require (reference_ui::referenceStatusLine (preparing).text == juce::String::fromUTF8 (u8"B PAGE · A PLAYING / PRESS B"),
                 "a ready song names the page, that A plays, and the press that plays it");
        using P = reference_audition::RuntimeSongPreparation;
        require (reference_ui::preparationWord (P { "pending", "queued", {}, {}, "working", 3 }) == "3 AHEAD IN QUEUE"
                     && reference_ui::preparationWord (P { "pending", "resolving", {}, {}, "working", 0 }) == "CHECKING"
                     && reference_ui::preparationWord (P { "pending", {}, "source_unavailable", "automatic", "idle", 0 }) == "NOT FOUND"
                     && reference_ui::preparationWord (P { "playable", "queued", {}, {}, "working", 0 }).isEmpty()
                     && reference_ui::preparationWord (P {}).isEmpty()
                     && i18n::translate ("3 AHEAD IN QUEUE", i18n::Language::japanese) != "3 AHEAD IN QUEUE",
                 "the B list says what Kirin OS is doing for a song that cannot play yet");
    }

    // Kirin OS を待つ段階は、Kirin OS が閉じていればできない（開くのが直し方）。どの役も同じ段階を引く。
    reference_audition::Snapshot kirin;
    kirin.osOnline = true;
    auto closed = named ("ready");
    closed.separateComparisons = true;
    for (const int slot : { 1, 2, 3 })
    {
        closed.comparisonSlot = slot;
        closed.versionStep = closed.checkStep = closed.referenceStep = reference_ui::runtime_view::libraryStep (kirin);
        require (reference_ui::referenceStatusLine (closed).kind == StatusKind::waiting, "a running Kirin OS is waited for");
    }
    kirin.osOnline = false;
    for (const int slot : { 1, 2, 3 })
    {
        closed.comparisonSlot = slot;
        closed.versionStep = closed.checkStep = closed.referenceStep = reference_ui::runtime_view::libraryStep (kirin);
        const auto line = reference_ui::referenceStatusLine (closed);
        require (line.kind == StatusKind::unable && line.text == "KIRIN OS IS CLOSED / OPEN KIRIN OS",
                 "a closed Kirin OS has to be opened, on every role's page: " + line.text);
    }

    // Blind の間は今の文のまま：どれが鳴っているかも、追従も言わない。
    auto blind = playing;
    blind.blindPhase = reference_ui::BlindPhase::active;
    blind.transportPlaying = true;
    blind.status = "BLIND / SOURCE IDENTITY HIDDEN";
    line = reference_ui::referenceStatusLine (blind);
    require (line.kind == StatusKind::ready && line.text == blind.status, "Blind keeps its own line");
    blind.blindPhase = reference_ui::BlindPhase::invalidated;
    require (reference_ui::referenceStatusLine (blind).kind == StatusKind::unable, "a stopped Blind cannot be heard");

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
    require (slowLine.kind == StatusKind::waiting && slowLine.text.contains ("CHECKING"),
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
    require (overdueLine.kind == StatusKind::waiting && overdueLine.text == "V: CHECKING",
             "an overdue wait remains checking");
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
