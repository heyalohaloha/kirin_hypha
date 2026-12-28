#pragma once
#include <memory>

// A／B／C／V の 4 つのボタン（左から A B C V）と、B（REF）の画面の REFERENCE SET・曲の選択。
// B の画面には V・C の選択を出さない。B が鳴らせないときは押すと理由を言う。
#include "ReferenceGuideContractTest.h"
#include "ReferenceCPlaybackPresentationTest.h"
#include "ReferenceStatusLineTest.h"
#include "ReferenceStatusFitTest.h"
#include "ReferenceCheckPageTest.h"
#include "ReferenceBlauertTest.h"
#include "ReferenceAComparisonTest.h"
#include "ReferenceADirectionTest.h"
#include "ReferenceJapaneseScreenTextTest.h"
#include "ReferenceStageTableTest.h"
#include "ReferenceRejectionReasonTest.h"
#include "ReferenceFollowAPageTest.h"
#include "ReferenceSongComparePageTest.h"

namespace hypha::tests
{
inline void verifyReferenceAbcvRoles()
{
    using namespace reference_guide_contract;
    verifyReferenceCPlaybackPresentation();
    verifyReferenceBlauertReadout();
    verifyReferenceAComparison();
    verifyReferenceADirection();
    verifyReferenceJapaneseScreenText();
    verifyReferenceStageTable();
    verifyReferenceRejectionReasons();
    verifyReferenceFollowAPages();
    verifyReferenceSongComparePage();
    verifyReferenceSongChoice();
    verifyUnsentCheckSet();
    verifyLongSongTitleKeepsVersion();
    // 2026-10-03：再生中でも、準備が自動で進む段階なら押した役を待たせる（押したことを捨てない）。
    // 利用者が動かす段階（Cue の外・この区間で合わない）は待たせず、理由を言う。
    {
        auto playing = named ("ready");
        playing.separateComparisons = playing.libraryReceived = playing.transportPlaying = true;
        playing.osAccess = os_access::State::ready;
        playing.referenceArmable = playing.versionArmable = false;
        playing.referenceStep = reference_ui::SourceStep::loadingAudio;
        playing.versionStep = reference_ui::SourceStep::aligning;
        require (reference_ui::canQueueReference (playing) && reference_ui::canQueueSource (playing, true),
                 "pressing B or V while it loads or aligns waits for it");
        playing.versionStep = reference_ui::SourceStep::playAnotherPassage;
        require (reference_ui::canQueueSource (playing, true),
                 "V waits for an ambiguous passage to become identifiable");
        playing.referenceStep = reference_ui::SourceStep::outsideCue;
        playing.versionStep = reference_ui::SourceStep::noMatchingPassage;
        require (! reference_ui::canQueueReference (playing) && ! reference_ui::canQueueSource (playing, true),
                 "a step the person must change is explained instead of waited for");
    }
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    for (const auto& size : observatory::sizePresets)
    {
        const i18n::ScopedLanguage scopedLanguage (language);
        const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
        auto& shell = *shellHeap;
        shell.setSize (size.width, size.height);
        shell.setDomain (observatory::Domain::reference);
        shell.setExternalAnalysisBodyActive (true);
        reference_ui::Component panel;
        panel.setVisible (true);
        panel.setPresentationContext (presentation::forEditor (size.width, size.height));
        panel.setSize (shell.analysisBodyBounds().getWidth(), shell.analysisBodyBounds().getHeight());
        auto state = named ("ready");
        state.targetsEnabled = true;
        state.songSets = { { "set-1", "Mastering refs   1 / 2" }, { "set-2", "Loud   2 / 2" } };
        state.songSetId = "set-1";
        state.songs = { { "e1/e1/song-1", "Song 1" }, { "e2/e2/song-2", "Song 2" } };
        state.songId = "e1/e1/song-1";
        // 曲の Kirin OS の値（Cue の LUFS-I と 12 帯域のスペクトル）。
        for (const auto& [lufs, tilt, prepared] : { std::tuple { -9.4, 0.0f, true }, std::tuple { -12.1, -6.0f, false } })
        {
            reference_ui::SongFact fact;
            fact.lufsI = lufs; fact.prepared = prepared;
            for (int band = 0; band < 12; ++band)
            {
                fact.centersHz.push_back (25.0 * std::pow (1.8, band));
                fact.medianDb.push_back (-30.0f - 2.5f * static_cast<float> (band) + tilt * static_cast<float> (band) / 11.0f);
            }
            state.songFacts.push_back (fact);
        }
        state.songFacts[1].preparation = { "pending", "queued", {}, {}, "working", 3 };  // Kirin OS が先に 3 曲を準備中
        state.blindLargeScreen = size.width >= 900 && size.height >= 600;
        state.referenceReady = state.referenceArmable = true;
        state.referenceStep = reference_ui::SourceStep::ready;
        state.comparisonSlot = 3;
        panel.setState (state);
        // どのボタンも今の大きさの文脈を持つ（MATCH だけが 100% の字のままだった。2026-10-06）。状態の行の中も含めて巡る。
        {
            std::set<juce::Component*> buttons;
            std::function<void (juce::Component&)> visit = [&] (juce::Component& parent)
            {
                for (auto* child : parent.getChildren())
                {
                    if (const auto width = child->getProperties()["presentation_width"]; ! width.isVoid())
                    {
                        buttons.insert (child);
                        require (static_cast<int> (width) == size.width,
                                 "every REF button has the editor's size (" + child->getComponentID() + " at " + juce::String (size.width) + ")");
                    }
                    visit (*child);
                }
            };
            visit (panel);
            visit (panel.footerStatusStrip());
            require (buttons.size() == 13, "the thirteen REF buttons (A B C V, DETAILS, MATCH, VERSION BLIND, action, LOOP, FOLLOW A and "
                                               "the song offset's three) are all visited (" + juce::String (static_cast<int> (buttons.size())) + ")");
        }
        auto* a = dynamic_cast<juce::TextButton*> (panel.findChildWithID ("reference-a"));
        auto* b = dynamic_cast<juce::TextButton*> (panel.findChildWithID ("reference-ref"));
        auto* c = dynamic_cast<juce::TextButton*> (panel.findChildWithID ("reference-c"));
        auto* v = dynamic_cast<juce::TextButton*> (panel.findChildWithID ("reference-b"));
        require (a && b && c && v, "A, B, C and V buttons exist");
        for (auto* button : { a, b, c, v })
            require (button->isVisible() && ! button->getBounds().isEmpty()
                         && panel.getLocalBounds().contains (button->getBounds()),
                     "every role button is reachable at " + juce::String (size.width));
        require (a->getX() < b->getX() && b->getX() < c->getX() && c->getX() < v->getX()
                     && b->getButtonText() == "B" && v->getButtonText() == "V",
                 "the buttons read A B C V from the left");
        auto* set = dynamic_cast<juce::ComboBox*> (panel.findChildWithID ("reference-song-set"));
        auto* song = dynamic_cast<juce::ComboBox*> (panel.findChildWithID ("reference-song"));
        auto* version = panel.findChildWithID ("reference-version");
        auto* check = panel.findChildWithID ("reference-check");
        require (set && song && version && check, "the B and V/C selectors exist");
        require (set->getTitle() == "Reference Set" && song->getTitle() == "Reference Song"
                     && b->getTooltip().contains ("Reference song"),
                 "the B controls keep their accessible Reference names");
        if (size.width == 450)
        {
            const bool ja = language == i18n::Language::japanese;
            const auto setHeading = ja ? juce::String::fromUTF8 (u8"セット") : juce::String ("SET");
            const auto songHeading = ja ? juce::String::fromUTF8 (u8"曲") : juce::String ("SONG");
            const auto setHelp = i18n::tr ("Choose a Reference set Kirin OS ranked for Hypha.");
            const auto songHelp = i18n::tr ("Choose the Reference song B plays. A stays the current DAW input.");
            require (set->getTooltip() == setHeading + ": Mastering refs   1 / 2\n" + setHelp
                         && song->getTooltip() == songHeading + ": Song 1\n" + songHelp,
                     "the 150% B hover preserves both exact localized headings, complete selected values and explanations");
        }
        else
            require (set->getTooltip().contains ("Reference set") && song->getTooltip().contains ("Reference song"),
                     "B's unchanged sizes keep their original picker descriptions");
        // B の曲と Reference のセットは、どの大きさでも選べる（2026-11-11）。
        require (set->isVisible() && song->isVisible() && ! version->isVisible() && ! check->isVisible()
                     && song->getText() == "Song 1" && set->getText() == "Mastering refs   1 / 2"
                     && song->isEnabled() && set->isEnabled()
                     && panel.getLocalBounds().contains (set->getBounds()) && panel.getLocalBounds().contains (song->getBounds())
                     && ! set->getBounds().intersects (song->getBounds()),
                 "the B page shows the Reference set and its songs at every size, " + juce::String (size.width));
        // B の流し方は100%ではDETAILSにあり、300%では手のずらしも使える。
        {
            const bool large = presentation::forEditor (size.width, size.height).density == observatory::Density::inspection;
            auto* bar = panel.findChildWithID ("reference-targets");
            auto* details = dynamic_cast<juce::Button*> (bar->findChildWithID ("reference-target-details"));
            if (size.width == 300) { require (details != nullptr, "compact B details exists"); details->onClick(); }
            auto* loop = dynamic_cast<juce::TextButton*> (panel.findChildWithID ("reference-loop"));
            auto* follow = dynamic_cast<juce::TextButton*> (panel.findChildWithID ("reference-follow-a"));
            auto* offset = dynamic_cast<juce::TextButton*> (panel.findChildWithID ("reference-offset"));
            const auto font = labelFont (presentation::forEditor (size.width, size.height), typography::TextRole::action,
                                         typography::Composition::information);
            require (loop && follow && offset && follow->isVisible() && loop->isVisible() == (size.width == 300 || size.width >= 450) && ! offset->isVisible()
                         && ! follow->getToggleState() && panel.getLocalBounds().contains (follow->getBounds())
                         && ! follow->getBounds().intersects (song->getBounds()) && ! follow->getBounds().intersects (set->getBounds())
                         && text_style::shownWidth (font, "FOLLOW A") <= static_cast<float> (follow->getWidth()),
                     "B offers FOLLOW A at every size, beside its song: " + juce::String (size.width));
            auto following = state;
            following.followA = true;
            panel.setState (following);
            require (follow->getToggleState() && offset->isVisible() == large
                         && (! large || (panel.getLocalBounds().contains (offset->getBounds()) && offset->getButtonText() == "0.00 s")),
                     "FOLLOW A shows the song's offset on the large B page: " + juce::String (size.width));
            panel.setState (state);
            if (size.width == 300) details->onClick();
        }
        {
            juce::Image image (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
            juce::Graphics graphics (image);
            text_style::ShownTextLog log;
            panel.paintEntireComponent (graphics, true);
            const auto shown = log.texts().joinIntoString ("|");
            require (!shown.containsIgnoreCase ("B set") && !shown.contains (juce::String::fromUTF8 (u8"Bセット")),
                     "the B page never exposes the internal set name");
            if (size.width >= 600)
                require (log.texts().contains (language == i18n::Language::japanese
                             ? juce::String::fromUTF8 (u8"セット") : juce::String ("SET"))
                             && log.texts().contains (language == i18n::Language::japanese
                             ? juce::String::fromUTF8 (u8"曲") : juce::String ("SONG")),
                         "the two B picker captions fit inside their controls at " + juce::String (size.width));
            if (presentation::forEditor (size.width, size.height).density == observatory::Density::inspection)
                require (log.texts().contains (language == i18n::Language::japanese
                             ? juce::String::fromUTF8 (u8"OS準備済") : juce::String ("OS READY")),
                         "the song list identifies OS readiness without implying decoded audio is ready: " + shown);
        }
        // KIRIN_REFERENCE_UI_ABCV_OUTPUT=<dir>：寸法ごとの B の画面を PNG に書き出す（見た目の確認用）。
        if (const auto directory = juce::SystemStats::getEnvironmentVariable ("KIRIN_REFERENCE_UI_ABCV_OUTPUT", {});
            directory.isNotEmpty())
        {
            juce::Image image (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
            juce::Graphics graphics (image);
            graphics.fillAll (juce::Colour (0xff16110d));
            panel.paintEntireComponent (graphics, true);
            juce::FileOutputStream stream { juce::File (directory).getChildFile ("abcv_b_" + juce::String (size.width)
                + (language == i18n::Language::japanese ? "_ja.png" : "_en.png")) };
            if (stream.openedOk()) { stream.setPosition (0); stream.truncate(); juce::PNGImageFormat().writeImageToStream (image, stream); }
        }

        auto* list = dynamic_cast<reference_ui::SongList*> (panel.findChildWithID ("reference-song-list"));
        require (list != nullptr, "the B song list exists");
        // 曲の一覧は 300% の B のページだけ（2026-10-06：200% にも 300% の並びが当たっていた）。隠れていれば下の確かめを飛ばす
        // のではなく、出るべき大きさで出ていることを確かめる。
        const bool inspection = presentation::forEditor (size.width, size.height).density == observatory::Density::inspection;
        require (list->isVisible() == inspection, "the B song list shows exactly at 300% (" + juce::String (size.width) + ")");
        if (list->isVisible())
        {
            require (list->rows().size() == 2 && list->rows()[0].selected && list->rows()[0].title == "Song 1"
                         && list->rows()[1].preparing && list->rows()[1].title == "Song 2" && list->rows()[1].preparation == "3 AHEAD IN QUEUE"
                         && std::abs (list->rows()[0].lufsI + 9.4) < 1.0e-9,
                     "the B page lists the songs with their Kirin OS loudness and state");
            // Exercise the existing list at the chart-first split without changing its layout.
            // The panel's current branch gives 52% rounded, so the lower bound on its
            // parent width produces a conservative 42% width (within one pixel).
            if (language == i18n::Language::japanese)
            {
                const auto oldBounds = list->getBounds();
                const auto chartWidth = (oldBounds.getWidth() * 100 - 50) / 52;
                const auto narrowWidth = chartWidth * 42 / 100;
                require (narrowWidth > 0 && narrowWidth < oldBounds.getWidth(), "42% B song list width");
                list->setBounds (oldBounds.withWidth (narrowWidth));
                juce::Image narrow (juce::Image::ARGB, narrowWidth, list->getHeight(), true);
                juce::Graphics g (narrow);
                text_style::ShownTextLog stateLog;
                list->paintEntireComponent (g, true);
                list->setBounds (oldBounds);
                const auto actual = stateLog.texts().joinIntoString ("|");
                require (stateLog.texts().contains (juce::String::fromUTF8 (u8"OS準備済"))
                            && stateLog.texts().contains (juce::String::fromUTF8 (u8"3曲待ち")),
                         "42% B STATE displays readiness and the entire numerical queue label: " + actual);
            }
            juce::String listed;
            list->onChoose = [&] (const juce::String& id) { listed = id; };
            list->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { 20.0f, 6.0f + 18.0f + 30.0f + 4.0f },
                juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, list, list, juce::Time(), { 20.0f, 58.0f }, juce::Time(), 1, false));
            require (listed == "e2/e2/song-2", "a row press chooses that song");
            // 2026-10-04：見出しの下の A の行（直近の窓、押せない）と、鳴っていない曲の押したときの gain（A の窓 − Cue の値）。
            {
                auto live = state;
                live.aWindowLoudness = -11.0;
                live.aWindowBlocks = 100;
                panel.setState (live);
                require (std::abs (list->rows()[0].gainDb + 1.6) < 1.0e-9 && ! std::isfinite (list->rows()[1].gainDb),
                         "every prepared B song shows the gain it would play at");
                listed.clear();
                list->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { 20.0f, 96.0f },
                    juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, list, list, juce::Time(), { 20.0f, 96.0f }, juce::Time(), 1, false));
                require (listed == "e2/e2/song-2", "with A's row on top, a press still chooses the song under it");
                listed.clear();
                list->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { 20.0f, 30.0f },
                    juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, list, list, juce::Time(), { 20.0f, 30.0f }, juce::Time(), 1, false));
                require (listed.isEmpty(), "A's row is not a song to choose");
                panel.setState (state);
            }
            // 押した行はすぐ選択中になり、PLAYING は実際に鳴っている曲に残る。鳴ってから動く。
            {
                auto switching = state;
                switching.songFacts[1].prepared = true;
                switching.songFacts[1].preparation = {};
                switching.songFacts[1].loaded = true;
                switching.songId = "e2/e2/song-2";
                switching.audibleSongId = "e1/e1/song-1";
                switching.bSelected = switching.audibleHeard = true;
                switching.audibleComparisonSlot = 3;
                panel.setState (switching);
                require (list->rows()[0].playing && ! list->rows()[0].selected && list->rows()[1].selected
                             && list->rows()[1].switching && ! list->rows()[1].playing,
                         "the pressed row is selected while the sounding song keeps PLAYING");
                const auto rowTexts = [&]
                {
                    juce::Image image (juce::Image::ARGB, list->getWidth(), list->getHeight(), true);
                    juce::Graphics graphics (image);
                    text_style::ShownTextLog log;
                    list->paintEntireComponent (graphics, true);
                    return log.texts();
                };
                const auto word = [&] (const char* english, const char* japanese)
                { return language == i18n::Language::japanese ? juce::String::fromUTF8 (japanese) : juce::String (english); };
                const auto switchingTexts = rowTexts();
                require (switchingTexts.contains (word ("SWITCHING", u8"切替中"))
                             && switchingTexts.contains (word ("PLAYING", u8"再生中")),
                         "the switching row fits whole in both languages: "
                         + juce::String (list->getWidth()) + "px " + switchingTexts.joinIntoString (" | "));
                switching.audibleSongId = "e2/e2/song-2";
                switching.songFacts[0].loaded = true;
                panel.setState (switching);
                require (list->rows()[1].playing && ! list->rows()[1].switching && ! list->rows()[0].playing && ! list->rows()[0].switching,
                         "PLAYING moves when the new song is heard");
                require (rowTexts().contains (word ("READY", u8"準備完了")), "a song Hypha checked reads READY");
                panel.setState (state);
            }
            // 見出し（上の 18 px）と、行の無い下の余白を押しても選ばない。
            for (const auto y : { 6.0f + 9.0f, 6.0f + 18.0f + 2.0f * 34.0f + 5.0f })  // 見出しと、2 行の下
            {
                listed.clear();
                list->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { 20.0f, y },
                    juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, list, list, juce::Time(), { 20.0f, y }, juce::Time(), 1, false));
                require (listed.isEmpty(), "pressing the header or the empty space chooses no song");
            }
            list->onChoose = [&panel] (const juce::String& id) { if (panel.onSelectSong) panel.onSelectSong (id); };
        }
        int auditions = 0;
        juce::String chosenSong, chosenSet, explained;
        panel.onSelectRef = [&] { ++auditions; };
        panel.onSelectSong = [&] (const juce::String& id) { chosenSong = id; };
        panel.onSelectSongSet = [&] (const juce::String& id) { chosenSet = id; };
        panel.onExplain = [&] (const juce::String& reason) { explained = reason; };
        b->onClick();
        song->setSelectedId (2, juce::sendNotificationSync);
        set->setSelectedId (2, juce::sendNotificationSync);
        require (auditions == 1 && chosenSong == "e2/e2/song-2" && chosenSet == "set-2" && explained.isEmpty(),
                 "B plays, and a song or a set is chosen on the B page");
        const auto readyImage = b->createComponentSnapshot (b->getLocalBounds());

        auto empty = state;
        empty.songSets.clear(); empty.songs.clear(); empty.songId.clear(); empty.songSetId.clear();
        empty.referenceReady = empty.referenceArmable = false;
        empty.referenceStep = reference_ui::SourceStep::rankSet;  // editor が Kirin OS の届き方と B セットから決める
        panel.setState (empty);
        const auto unavailableImage = b->createComponentSnapshot (b->getLocalBounds());
        long readyInk = 0, unavailableInk = 0;
        for (int y = 3; y < readyImage.getHeight() - 3; ++y)
            for (int x = 3; x < readyImage.getWidth() - 3; ++x)
            {
                const auto readyPixel = readyImage.getPixelAt (x, y), unavailablePixel = unavailableImage.getPixelAt (x, y);
                readyInk += readyPixel.getRed() + readyPixel.getGreen() + readyPixel.getBlue();
                unavailableInk += unavailablePixel.getRed() + unavailablePixel.getGreen() + unavailablePixel.getBlue();
            }
        require (unavailableInk < readyInk, "an unavailable B is visibly quieter than a ready B");
        b->onClick();
        require (auditions == 1 && explained == "B: Rank a Reference set for Hypha in Kirin OS",
                 "a B that cannot play says why instead of doing nothing");
        for (const auto step : { reference_ui::SourceStep::rankSet, reference_ui::SourceStep::setsNotRead })
        {
            empty.referenceStep = step;
            panel.setState (empty);
            const auto statusArea = shell.statusStripFolded() ? panel.footerStatusStrip().getLocalBounds()
                : shell.statusStripBounds().withPosition (0, 0);
            const auto layout = panel.statusTextLayout (statusArea);
            const auto shown = text_style::shownText (layout.line.text);
            const auto reason = shown.replace (juce::String::fromUTF8 (u8" ／"), " /")
                .upToFirstOccurrenceOf (" /", false, false).trimEnd();
            const auto font = labelFont (presentation::forEditor (size.width, size.height), typography::TextRole::readout,
                                         typography::Composition::information);
            require (reason.containsIgnoreCase ("Reference") && layout.text.startsWith (reason)
                         && text_style::shownWidth (font, reason) <= static_cast<float> (layout.textArea.getWidth()),
                     "the complete Reference source reason fits at " + juce::String (size.width));
        }

        state.comparisonSlot = 1;
        panel.setState (state);
        require (! set->isVisible() && ! song->isVisible() && version->isVisible(),
                 "the V page keeps its own selectors");

        // One C press must first select the visual slot and then audition it, at every size.
        auto sized = state;
        sized.blindLargeScreen = size.width >= 900;
        sized.versionReady = sized.checkReady = true;
        sized.versionStep = sized.checkStep = reference_ui::SourceStep::ready;
        panel.setState (sized);
        const auto fixedBounds = panel.getBounds();
        juce::StringArray presses;
        bool heardV = false;
        panel.onSelectVisualSlot = [&] (int slot) { presses.add ("visual " + juce::String (slot)); };
        panel.onSelectB = [&] { heardV = true; };
        panel.onSelectC = [&] { presses.add ("audition C"); };
        c->onClick();
        require (presses == juce::StringArray { "visual 2", "audition C" } && panel.getBounds() == fixedBounds,
                 "one C press selects and auditions C without resizing at every supported size");
        v->onClick();
        require (heardV, "V keeps its direct audition at every supported size");
        auto notReady = sized;
        notReady.checkReady = notReady.checkArmable = false;
        notReady.libraryReceived = false;
        panel.setState (notReady);
        presses.clear();
        juce::String reason;
        panel.onExplain = [&] (const juce::String& text) { reason = text; };
        c->onClick();
        require (presses == juce::StringArray { "visual 2" } && reason.isNotEmpty() && panel.getBounds() == fixedBounds,
                 "unprepared C explains why instead of auditioning or resizing");
        panel.setState (sized);
        if (sized.blindLargeScreen)
        {
            sized.transportPlaying = true; sized.versionReady = sized.versionArmable = false;
            sized.versionStep = reference_ui::SourceStep::noMatchingPassage;
            sized.versionRejectionCode = "reference_alignment_no_match";
            panel.setState (sized); heardV = false;
            v->onClick();
            require (! heardV, "pressing V with no matching passage remains refused");
        }
        panel.onSelectVisualSlot = {}; panel.onSelectB = {}; panel.onSelectC = {};
        panel.onSelectRef = {}; panel.onSelectSong = {}; panel.onSelectSongSet = {}; panel.onExplain = {};
    }
}
}
