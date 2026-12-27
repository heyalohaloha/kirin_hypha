#pragma once
#include <memory>

// B・C の流し方（LOOP／FOLLOW A）の画面と状態の行（2026-11-11）。
//  - C の画面（300%）は Cue の段の CUE の右に LOOP と FOLLOW A、FOLLOW A のときだけ手のずらし（- / 今の量 / +）。
//    時間軸はその右に残る。押すと B・C の流し方・見ている役のずらしを頼む。
//  - 鳴っている B・C が FOLLOW A なら、状態の行は区間の代わりに「B FOLLOW A」（ずらしがあれば量も）と言う。
//  - A の位置が曲の外：「B PAST SONG END, A PLAYING / MOVE A BACK OR CHOOSE LOOP」など。待っている戻しも同じ文。
//  - 説明はどれも 300% の足元の行（部品の説明の狭い方）に両言語で入り、日本語に英語の文が残らない。
#include "ReferenceHoverHelpTest.h"
#include "ReferenceJapaneseScreenTextTest.h"
#include "../src/HyphaReferenceCueSummary.h"
#include "../src/HyphaReferenceGuide.h"
#include "../src/HyphaReferenceHelpText.h"
#include "../src/HyphaReferencePendingUI.h"
#include "../src/HyphaReferencePreparationWatch.h"
#include "../src/HyphaReferencePreviewGain.h"

namespace hypha::tests
{
inline void verifyReferenceFollowAPages()
{
    using namespace reference_guide_contract;
    using reference_ui::SourceStep;
    const auto japanese = [] (const juce::String& english) { return i18n::translate (english, i18n::Language::japanese); };
    const auto u8 = [] (const char* text) { return juce::String::fromUTF8 (text); };
    require (reference_ui::followOffsetText (0.0) == "0.00 s" && reference_ui::followOffsetText (0.004) == "0.00 s"
                 && reference_ui::followOffsetText (0.25) == "+0.25 s" && reference_ui::followOffsetText (-1.2) == "-1.20 s",
             "the offset reads in seconds with its sign");

    // 鳴っている B・C の FOLLOW A。区間とループは言わない。
    auto playing = named ("ready");
    playing.separateComparisons = playing.libraryReceived = playing.transportPlaying = playing.bSelected = true;
    playing.audibleHeard = true;
    playing.osAccess = os_access::State::ready;
    playing.comparisonSlot = playing.audibleComparisonSlot = 3;
    playing.tracking = reference_audition::TrackingState::fixed;  // FOLLOW A は押した時に曲全体で合わせて固定
    playing.followA = true;
    playing.songs = { { "s1", "Song" } }; playing.songId = playing.audibleSongId = "s1"; playing.songFacts.resize (1);
    playing.songFacts[0].part = reference_audition::CuePart::chorus;
    playing.songFacts[0].partStartSeconds = 173.0; playing.songFacts[0].partEndSeconds = 187.0;
    auto line = reference_ui::referenceStatusLine (playing).text;
    require (line.startsWith ("B FOLLOW A  /  WHOLE SONG MATCHED TO A (ALL), FIXED") && ! line.contains ("CHORUS") && ! line.contains ("LOOP")
                 && japanese (line).startsWith (u8 (u8"B：Aの位置"))
                 && japanese (line).contains (u8 (u8"曲全体の音量をA全体に合わせて固定"))
                 && ! japanese (line).contains (u8 (u8"繰り返し")) && ! japanese (line).contains (u8 (u8"サビ")),
             "B in FOLLOW A says so instead of its looped section, and how its level is set, in both languages: "
                 + line + " / " + japanese (line));
    playing.audibleFollowOffsetSeconds = 0.25;
    line = reference_ui::referenceStatusLine (playing).text;
    require (line.startsWith ("B FOLLOW A +0.25 s  /  ") && japanese (line).startsWith (u8 (u8"B：Aの位置+0.25秒")),
             "B names its offset: " + line + " / " + japanese (line));
    playing.comparisonSlot = playing.audibleComparisonSlot = 2; playing.audibleFollowOffsetSeconds = -1.2;
    playing.tracking = reference_audition::TrackingState::fixed;
    line = reference_ui::referenceStatusLine (playing).text;
    require (line.startsWith ("C FOLLOW A -1.20 s  /  WHOLE SONG MATCHED TO A (ALL), FIXED") && japanese (line).startsWith (u8 (u8"C：Aの位置-1.20秒")),
             "C in FOLLOW A says so with a negative offset: " + line + " / " + japanese (line));

    // 曲の外：A が鳴っていることと、どうすれば聴けるか。押した後に待っている戻しも同じ文。
    auto outside = named ("ready");
    outside.separateComparisons = outside.libraryReceived = outside.osOnline = outside.transportPlaying = outside.aAvailable = true;
    outside.osAccess = os_access::State::ready;
    outside.songSets = { { "set", "Set   1 / 1" } };
    outside.comparisonSlot = 3; outside.followA = true;
    outside.referenceStep = SourceStep::pastSongEnd;
    line = reference_ui::referenceStatusLine (outside).text;
    require (line == "B PAST SONG END, A PLAYING / MOVE A BACK OR CHOOSE LOOP"
                 && japanese (line) == u8 (u8"Bの曲は終了・Aを再生中 ／ 再生位置を戻すかLOOPを選択"),
             "past the song's end the page says A plays and how to hear B: " + line + " / " + japanese (line));
    outside.referenceStep = SourceStep::beforeSongStart;
    line = reference_ui::referenceStatusLine (outside).text;
    require (line == "B BEFORE SONG START, A PLAYING / KEEP PLAYING"
                 && japanese (line) == u8 (u8"Bの曲の始まりより前です・Aを再生中 ／ 再生を継続"),
             "before the song's start the page says A plays until B starts: " + line + " / " + japanese (line));
    // 曲の外で押した B・C は待つ（断らない）：押せる形で、待っている間は何を待つかを言う。V は今までどおり。
    outside.referenceStep = SourceStep::pastSongEnd; outside.checkStep = SourceStep::beforeSongStart;
    outside.versionStep = SourceStep::outsideVersion;
    require (reference_ui::canQueueReference (outside) && reference_ui::canQueueSource (outside, false)
                 && ! reference_ui::canQueueSource (outside, true),
             "a B or C press outside the song is remembered; V outside its Version is still explained");
    outside.referenceStep = SourceStep::ready;
    for (const auto& [code, english, japaneseText] : {
             std::tuple { "reference_follow_past_end", "Playhead past the end of C's song; move it back to play",
                          u8"Cの曲の終わりを過ぎています。再生位置を戻すとCが鳴ります" },
             std::tuple { "reference_follow_before_start", "Playhead before the start of C's song; keep playing",
                          u8"Cの曲の始まりより前です。再生位置が進むとCが鳴ります" } })
    {
        outside.pendingAudition = { 2, reference_audition::PendingAuditionView::Stage::checking, code };
        const auto waiting = reference_ui::referenceStatusLine (outside);
        require (waiting.text == english && japanese (waiting.text) == u8 (japaneseText) && waiting.kind == reference_ui::StatusKind::waiting,
                 "a remembered C says what it waits for, in both languages: " + waiting.text + " / " + japanese (waiting.text));
    }
    // An already-stamped generic timeout must not obscure the live reason for B or C.
    for (const int role : { 3, 2 })
    for (const auto step : { SourceStep::pastSongEnd, SourceStep::beforeSongStart })
    {
        const bool end = step == SourceStep::pastSongEnd;
        const juce::String name (reference_ui::roleLetter (role));
        const auto english = end ? "Playhead past the end of " + name + "'s song; move it back to play"
                                 : "Playhead before the start of " + name + "'s song; keep playing";
        const auto translated = end ? name + u8 (u8"の曲の終わりを過ぎています。再生位置を戻すと") + name + u8 (u8"が鳴ります")
                                    : name + u8 (u8"の曲の始まりより前です。再生位置が進むと") + name + u8 (u8"が鳴ります");
        auto waited = outside;
        waited.comparisonSlot = role;
        waited.pendingAudition = { role, reference_audition::PendingAuditionView::Stage::checking,
                                   end ? "reference_follow_past_end" : "reference_follow_before_start" };
        waited.preparationOverdue = reference_ui::PreparationWatch::pressOverdueLine;
        const auto model = reference_ui::referenceStatusLine (waited);
        require (model.kind == reference_ui::StatusKind::waiting && model.text == english
                 && japanese (model.text) == translated,
                 "after the budget, FOLLOW A still gives the position reason for " + name + ": " + model.text);
        require (model.startsWithBPositionWait == (role == 3),
                 "only the B position wait allows a reason-only status fallback");

        reference_ui::PreparationWatch watch;
        using Budget = reference_ui::PreparationBudget;
        const auto watchFor = [&] (SourceStep source, double clock) {
            return watch.observe (role, source, false, true, true, clock, true);
        };
        require (watchFor (SourceStep::preparing, 1.0).isEmpty()
                 && watchFor (step, 1.5).isEmpty()
                 && watchFor (step, 50.0).isEmpty() && watchFor (step, 500.0).isEmpty(),
                 "waiting for a playhead position does not consume the preparation budget");
        require (watchFor (SourceStep::preparing, 501.0).isEmpty()
                 && watchFor (SourceStep::preparing, 501.0 + Budget::pressSeconds - 0.01).isEmpty()
                 && watchFor (SourceStep::preparing, 501.0 + Budget::pressSeconds + 0.01)
                    == reference_ui::PreparationWatch::pressOverdueLine,
                 "actual preparation still has its whole usual wait budget after coming back into range");

        // Now use the actual steady state (no stale timeout) at each logical size.
        waited.preparationOverdue.clear();
        waited.checkStep = waited.referenceStep = step;
        waited.checkReady = false;
        for (const bool guideWanted : {false, true})
        {
            if (guideWanted && role != 2) continue;
            waited.versionReady = ! guideWanted;
            const auto guide = reference_ui::guide (waited);
            require (guide.shown == guideWanted && (! guideWanted || guide.detail == english),
                     "C's ordinary guide, when visible instead of its status, keeps the same exact position reason");
            for (const auto language : {i18n::Language::english, i18n::Language::japanese})
            for (const auto& size : observatory::sizePresets)
            {
                const i18n::ScopedLanguage scoped (language);
                const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
                auto& shell = *shellHeap;
                shell.setSize (size.width, size.height); shell.setDomain (observatory::Domain::reference);
                shell.setExternalAnalysisBodyActive (true);
                reference_ui::Component view;
                view.setPresentationContext (presentation::forEditor (size.width, size.height));
                shell.addAndMakeVisible (view);
                waited.blindLargeScreen = size.density == observatory::Density::inspection;
                const auto footer = shell.statusStripBounds();
                const bool external = role == 3 && ! shell.statusStripFolded() && ! footer.isEmpty();
                view.setStatusInFooter (external);
                view.setBounds (shell.analysisBodyBounds());
                view.setState (waited);
                auto& strip = view.footerStatusStrip();
                if (external)
                {
                    shell.addAndMakeVisible (strip);
                    strip.setInFooter (true);
                    strip.setBounds (footer);
                }
                const juce::String letter (reference_ui::roleLetter (role));
                const juce::String reason = language == i18n::Language::japanese
                    ? (end ? letter + u8 (u8"の曲の終わりを過ぎています")
                           : letter + u8 (u8"の曲の始まりより前です"))
                    : (end ? "Playhead past the end of " + letter + "'s song" : "Playhead before the start of " + letter + "'s song");
                text_style::ShownTextLog visible;
                juce::Image image (juce::Image::ARGB, size.width, size.height, true);
                juce::Graphics graphics (image);
                shell.paintEntireComponent (graphics, true);
                const auto drawn = visible.texts().joinIntoString (" ");
                require (drawn.contains (reason), "the position reason is visible on the actual B/C surface ("
                         + juce::String (size.label) + ", " + name + "): " + drawn);
                if (! guideWanted && ! drawn.contains (text_style::shownText (english)))
                {
                    require (strip.getTooltip() == english, "shortened status still makes its complete reason available");
                    if (role == 3 && size.width == 300)
                        require (visible.texts().contains (reason), "100% B draws the entire first clause only, not half of the second");
                }
            }
        }
    }
    outside.pendingAudition = { 2, reference_audition::PendingAuditionView::Stage::startFailed, "reference_follow_past_end" };
    require (reference_ui::referenceStatusLine (outside).text == "C PAST SONG END, A PLAYING / MOVE A BACK OR CHOOSE LOOP",
             "a press that did not wait says why with the stage's line");

    // 押す前の MATCH の読み：FOLLOW A は曲全体の値と A の ALL の窓（B は選んでいる曲だけ、ほかの曲は押すまで出さない）。
    {
        auto preview = named ("ready");
        preview.followA = true; preview.aWindowLoudness = -10.0; preview.wholeSongLoudness = -13.0; preview.cueLoudness = -8.0;
        preview.comparisonMode = "loudness_match"; preview.comparisonSlot = 2;
        reference_ui::SongFact fact; fact.lufsI = -8.0; fact.prepared = true;
        require (std::abs (reference_ui::songPreviewGainDb (preview, fact, true) - 3.0) < 1.0e-9
                     && ! std::isfinite (reference_ui::songPreviewGainDb (preview, fact, false))
                     && std::abs (reference_ui::comparisonGainDb (preview) - 3.0) < 1.0e-9,
                 "FOLLOW A previews the whole-song MATCH");
        preview.followA = false;
        require (std::abs (reference_ui::songPreviewGainDb (preview, fact, false) + 2.0) < 1.0e-9
                     && std::abs (reference_ui::comparisonGainDb (preview) + 2.0) < 1.0e-9,
                 "LOOP previews the Cue's MATCH as before");
    }

    // C の画面（300%）の Cue の段。
    auto check = named ("ready");
    check.separateComparisons = check.libraryReceived = check.osOnline = true;
    check.osAccess = os_access::State::ready;
    check.comparisonSlot = 2;
    check.checks = { { "chk-low/cand-1", "Low End  /  Song 1" } };
    check.checkId = "chk-low/cand-1";
    check.cueStartSeconds = 62.0; check.cueEndSeconds = 92.0; check.sourceDurationSeconds = 295.0; check.cueLoops = true;
    reference_ui::Component panel;
    panel.setVisible (true);
    panel.setPresentationContext (presentation::forEditor (900, 600));
    panel.setSize (888, 470);
    panel.setState (check);
    const auto button = [&] (const char* id) { return dynamic_cast<juce::TextButton*> (panel.findChildWithID (id)); };
    auto* loop = button ("reference-loop");
    auto* follow = button ("reference-follow-a");
    auto* back = button ("reference-offset-back");
    auto* offset = button ("reference-offset");
    auto* ahead = button ("reference-offset-ahead");
    auto* details = button ("reference-check-details");
    const auto* checkChoice = panel.findChildWithID ("reference-check-choice");
    require (loop && follow && back && offset && ahead && details && checkChoice, "the playback controls and first rail exist");
    require (loop->isVisible() && follow->isVisible() && loop->getToggleState() && ! follow->getToggleState()
                 && ! back->isVisible() && ! offset->isVisible() && ! ahead->isVisible()
                 && panel.getLocalBounds().contains (follow->getBounds()) && loop->getRight() < follow->getX()
                 && panel.getLocalBounds().contains (loop->getBounds())
                 && loop->getHeight() >= 20 && follow->getHeight() >= 20
                 && loop->getY() >= checkChoice->getBottom() && loop->getBottom() <= checkChoice->getBottom() + 36
                 && loop->getBounds().getCentreY() == follow->getBounds().getCentreY()
                 && loop->getBounds().getCentreY() == details->getBounds().getCentreY()
                 && follow->getRight() < details->getX(),
             "the C page offers LOOP (on) and FOLLOW A on the top second rail below the selector");
    // 描いた文（言語ごと）。LOOP の Cue の段は Cue の位置とループを言う。
    const auto shownTexts = [] (reference_ui::Component& page, i18n::Language language)
    {
        const i18n::ScopedLanguage scoped (language);
        juce::Image image (juce::Image::ARGB, page.getWidth(), page.getHeight(), true);
        juce::Graphics graphics (image);
        text_style::ShownTextLog log;
        page.paintEntireComponent (graphics, true);
        return log.texts();
    };
    details->onClick();
    require (shownTexts (panel, i18n::Language::english).contains ("CUE 1:02-1:32 / LOOP / 4:55")
                 && helpTextsOf (panel).count (reference_ui::help_text::cueBar) == 1,
             "in LOOP the Cue bar names the Cue and its loop");
    bool asked = false, wanted = true;
    panel.onSetFollowA = [&] (bool next) { asked = true; wanted = next; };
    follow->onClick();
    require (asked && wanted, "FOLLOW A asks for the whole song at A's position");
    asked = false;
    loop->onClick();
    require (asked && ! wanted, "LOOP asks for the repeated Cue");
    check.followA = true; check.followOffsetSeconds = 0.5;
    panel.setState (check);
    require (follow->getToggleState() && ! loop->getToggleState() && back->isVisible() && offset->isVisible() && ahead->isVisible()
                 && offset->getButtonText() == "+0.50 s" && back->getRight() < offset->getX() && offset->getRight() < ahead->getX()
                 && panel.getLocalBounds().contains (ahead->getBounds()),
             "FOLLOW A shows the song's offset beside it");
    // KIRIN_REFERENCE_UI_ABCV_OUTPUT=<dir>：FOLLOW A の C の画面を PNG に書き出す（見た目の確認用）。
    if (const auto directory = juce::SystemStats::getEnvironmentVariable ("KIRIN_REFERENCE_UI_ABCV_OUTPUT", {}); directory.isNotEmpty())
    {
        juce::Image image (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
        juce::Graphics graphics (image);
        graphics.fillAll (juce::Colour (0xff16110d));
        panel.paintEntireComponent (graphics, true);
        juce::FileOutputStream stream { juce::File (directory).getChildFile ("abcv_c_900_follow_a.png") };
        if (stream.openedOk()) { stream.setPosition (0); stream.truncate(); juce::PNGImageFormat().writeImageToStream (image, stream); }
    }
    int slot = 0; double nudged = 0.0;
    panel.onNudgeFollow = [&] (int role, double seconds) { slot = role; nudged = seconds; };
    panel.onResetFollow = [&] (int role) { slot = -role; };
    ahead->onClick();
    require (slot == 2 && std::abs (nudged - 0.1) < 1.0e-12, "+ moves C's song 0.1 s ahead");
    back->onClick();
    require (slot == 2 && std::abs (nudged + 0.1) < 1.0e-12, "- moves C's song 0.1 s back");
    offset->onClick();
    require (slot == -2, "the offset returns to 0 when pressed");
    // 時間軸は流し方の右に残り、FOLLOW A では曲全体と「FOLLOW A +0.50 S」を言う。Cue とループは言わない（日英）。
    const auto texts = helpTextsOf (panel);
    require (texts.count (reference_ui::help_text::cueBarFollow) == 1 && texts.count (reference_ui::help_text::cueBar) == 0
                 && texts.count (reference_ui::help_text::followA) == 1 && texts.count (reference_ui::help_text::offset) == 1,
             "the Cue bar stays beside the playback controls and explains FOLLOW A");
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const auto shown = shownTexts (panel, language);
        const auto joined = shown.joinIntoString ("|");
        require (joined.contains ("FOLLOW A +0.50 s") && joined.contains ("4:55") && ! joined.contains ("1:02-1:32")
                     && ! joined.contains (" LOOP") && ! joined.contains ("LOOP ") && ! joined.contains (juce::String::fromUTF8 (u8"繰り返し")),
                 "in FOLLOW A the Cue bar shows the whole song with its offset, never the Cue or LOOP: " + joined);
    }
    check.followOffsetSeconds = 0.0;
    panel.setState (check);
    require (shownTexts (panel, i18n::Language::english).contains ("FOLLOW A / 4:55"), "no offset, no amount on the Cue bar");
    // B の画面（300%）で B が FOLLOW A で鳴っている：状態の行も描いた文も LOOP と言わない（Balance の凡例は値の区間の名前）。
    {
        reference_ui::Component bPage;
        bPage.setVisible (true);
        bPage.setPresentationContext (presentation::forEditor (900, 600));
        bPage.setSize (888, 470);
        auto b = named ("ready");
        b.separateComparisons = b.libraryReceived = b.osOnline = b.transportPlaying = b.bSelected = true;
        b.audibleHeard = true;
        b.osAccess = os_access::State::ready;
        b.comparisonSlot = b.audibleComparisonSlot = 3; b.followA = true; b.referenceWraps = true;
        b.tracking = reference_audition::TrackingState::following;
        b.songSets = { { "set", "Set   1 / 1" } }; b.songSetId = "set";
        b.songs = { { "s1", "Song" } }; b.songId = b.audibleSongId = "s1"; b.songFacts.resize (1);
        b.songFacts[0].part = reference_audition::CuePart::chorus;
        b.songFacts[0].partStartSeconds = 173.0; b.songFacts[0].partEndSeconds = 187.0;
        bPage.setState (b);
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        {
            const auto joined = shownTexts (bPage, language).joinIntoString ("|");
            // While B is actually heard the header names it (HyphaReferenceBalanceDisplay.inc:20-25) and the
            // footer drops the same "B FOLLOWS A" (HyphaReferenceStatusRow.cpp:306-315).
            require (! joined.contains (" LOOP") && ! joined.contains (juce::String::fromUTF8 (u8"繰り返し"))
                         && (joined.contains ("B FOLLOW A") || joined.contains (juce::String::fromUTF8 (u8"B：Aの位置"))
                             || joined.contains ("B plays the whole song from A's position")
                             || joined.contains (juce::String::fromUTF8 (u8"B再生中：曲全体をAの位置から"))),
                     "B playing in FOLLOW A never reads as a loop on its page: " + joined);
        }
    }
    verifyReferenceHelpFits ({ reference_ui::help_text::loop, reference_ui::help_text::followA, reference_ui::help_text::earlier,
                               reference_ui::help_text::offset, reference_ui::help_text::later, reference_ui::help_text::cueBarFollow });
    for (const auto* help : { reference_ui::help_text::loop, reference_ui::help_text::followA, reference_ui::help_text::earlier,
                              reference_ui::help_text::offset, reference_ui::help_text::later, reference_ui::help_text::cueBarFollow })
        require (i18n::hasTranslation (help), "every playback help has Japanese: " + juce::String (help));
}
}
