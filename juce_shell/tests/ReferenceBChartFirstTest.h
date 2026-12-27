#pragma once
#include <memory>

#include "ReferenceGuideContractTest.h"
#include "../src/HyphaReferenceBalance.h"
#include "../src/HyphaReferenceLegend.h"
#include "../src/HyphaReferenceSongList.h"

namespace hypha::tests
{
inline void verifyReferenceBApprovedCopyWidths()
{
    using namespace reference_guide_contract;
    // These are the agreed strings from the language review, not a shadow
    // dictionary. The locale implementation and its own tests are independent.
    const auto en = monoFont (presentation::forEditor (300, 200), typography::TextRole::status);
    const auto ja = nativeTextFontLike (en);
    const auto glyph = juce::String::fromUTF8 (u8"中");
    for (const auto& [key, proposed] : { std::pair { "B STOPPED", u8"Bは停止中" },
                                        // NOT FOUND は「見つかりません」。100% の字数の枠ではなく、下の実際の STATE の欄で照らす。
                                        std::pair { "CLOSE DETAILS FOR CHART", u8"「詳細」を閉じてグラフを表示" } })
    {
        const auto value = juce::String::fromUTF8 (proposed);
        const auto limit = en.getStringWidthFloat (key) + 2.0f * ja.getStringWidthFloat (glyph) + 1.0f;
        require (ja.getStringWidthFloat (value) <= limit,
                 "B's approved Japanese copy fits its 100% language budget: " + juce::String (key));
    }

    // Measure the actual 300% STATE cell in Japanese: the list widens the STATE column for the shown words.
    const i18n::ScopedLanguage scope (i18n::Language::japanese);
    const auto context = presentation::forEditor (900, 600);
    reference_ui::SongList list;
    list.setVisible (true);
    list.setSize (juce::roundToInt ((900 - 12) * 0.42f), 340);
    reference_ui::SongList::Row song;
    song.id = "fixture-missing"; song.title = "Synthetic";
    song.preparation = "NOT FOUND"; song.preparing = true;
    list.setRows ({ song }, context);
    juce::Image image (juce::Image::ARGB, list.getWidth(), list.getHeight(), true);
    juce::Graphics graphics (image);
    text_style::ShownTextLog shown;
    list.paintEntireComponent (graphics, true);
    const auto row = shown.texts().indexOf (juce::String::fromUTF8 (u8"見つかりません"));
    require (row >= 0, "B's 42% list really draws the unavailable-song STATE");
    const auto cell = shown.areas()[static_cast<size_t> (row)];
    bool gold = false;  // C の表の「見つかりません」と同じ金で描く
    const auto inked = cell.getSmallestIntegerContainer().getIntersection (image.getBounds());
    for (int y = inked.getY(); y < inked.getBottom(); ++y)
        for (int x = inked.getX(); x < inked.getRight(); ++x)
            gold = gold || image.getPixelAt (x, y).getRed() - image.getPixelAt (x, y).getBlue() > 60;
    require (gold, "B's unavailable-song STATE is drawn in gold, not grey");
    const auto font = monoFont (context, typography::TextRole::unit, typography::Composition::information);
    const auto missing = juce::String::fromUTF8 (u8"見つかりません");
    const auto needed = nativeTextFontLike (font).getStringWidthFloat (missing);
    require (cell.getWidth() >= needed, "B's actual STATE cell fits approved Japanese without an ellipsis: "
             + juce::String (cell.getWidth(), 2) + " px available, " + juce::String (needed, 2) + " px needed");
}

inline void verifyReferenceBChartFirst()
{
    using namespace reference_guide_contract;
    verifyReferenceBApprovedCopyWidths();
    auto b = named ("ready");
    b.separateComparisons = b.libraryReceived = b.osOnline = true;
    b.osAccess = os_access::State::ready;
    b.comparisonSlot = 3;
    b.songs = { { "song-a", "Synthetic reference song with a long title" } };
    b.songId = b.audibleSongId = "song-a";
    b.songFacts.resize (1);
    b.songSets = { { "set-a", "Synthetic set" } };
    b.songSetId = "set-a";
    b.targetsEnabled = b.referenceArmable = b.referenceReady = true;
    b.referenceStep = reference_ui::SourceStep::ready;

    auto playing = b;
    playing.transportPlaying = playing.bSelected = playing.audibleHeard = playing.referenceWraps = true;
    playing.audibleComparisonSlot = 3;
    playing.songFacts[0].part = reference_audition::CuePart::chorus;
    playing.songFacts[0].partStartSeconds = 72.0;
    playing.songFacts[0].partEndSeconds = 100.0;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        const auto japanese = language == i18n::Language::japanese;
        require (reference_ui::chartFirstAudibleB (playing) == (japanese
                     ? juce::String::fromUTF8 (u8"B再生中：サビ 1:12–1:40を繰り返し")
                     : juce::String::fromUTF8 (u8"B plays chorus 1:12–1:40, looping")),
                 "B labels the real loop range separately from the selected legend");
        auto whole = playing;
        whole.followA = true;
        require (reference_ui::chartFirstAudibleB (whole) == (japanese
                     ? juce::String::fromUTF8 (u8"B再生中：曲全体をAの位置から")
                     : juce::String ("B plays the whole song from A's position")), "FOLLOW names A's position");
        whole.audibleHeard = false;
        require (reference_ui::chartFirstAudibleB (whole).isEmpty(), "B says nothing when the source is not heard");
    }
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        for (const auto& size : observatory::sizePresets)
        {
            if (size.width < 450) continue;
            const i18n::ScopedLanguage scoped (language);
            const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
            auto& shell = *shellHeap;
            shell.setSize (size.width, size.height);
            shell.setDomain (observatory::Domain::reference);
            shell.setExternalAnalysisBodyActive (true);
            reference_ui::Component view;
            shell.addAndMakeVisible (view);
            view.setPresentationContext (presentation::forEditor (size.width, size.height));
            view.setBounds (shell.analysisBodyBounds());
            b.blindLargeScreen = size.width >= 900;
            auto shownState = b;
            const bool japanese = language == i18n::Language::japanese;
            if (size.width == 450)
                shownState.songs[0].label = japanese ? juce::String::fromUTF8 (u8"春夏秋冬海山川空星月花風") : juce::String ("IndependentSyntheticReferenceForWidth");
            view.setState (shownState);

            const auto* loop = view.findChildWithID ("reference-loop");
            const auto* follow = view.findChildWithID ("reference-follow-a");
            require (loop && follow && loop->isVisible() && follow->isVisible()
                         && loop->getY() == follow->getY() && loop->getHeight() >= 20
                         && follow->getHeight() >= 20 && loop->getRight() <= follow->getX(),
                     "B chart-first keeps separate LOOP and FOLLOW A on the second row at " + juce::String (size.width));
            auto* set = view.findChildWithID ("reference-song-set");
            auto* song = view.findChildWithID ("reference-song");
            const auto* target = view.findChildWithID ("reference-targets");
            const auto* drop = target != nullptr ? target->findChildWithID ("reference-target-summary") : nullptr;
            const auto* details = target != nullptr ? target->findChildWithID ("reference-target-details") : nullptr;
            const auto* list = view.findChildWithID ("reference-song-list");
            const auto* role = view.findChildWithID ("reference-a");
            const auto* overlay = view.findChildWithID ("reference-overlay");
            const auto area = view.observationWindowBounds();
            const auto minHeight = size.width == 450 ? 96 : size.width == 600 ? 180 : 340;
            require (set && song && role && set->getY() == song->getY() && set->getY() == role->getY()
                         && set->getHeight() == (size.width < 900 ? 24 : 28) && set->getRight() + 6 == song->getX()
                         && (size.width == 450 ? set->getWidth() == 76 && role->getWidth() == 32 && song->getWidth() > set->getWidth()
                                               : set->getWidth() == (size.width == 600 ? 154 : 230)),
                     "B shares the compact first visual row");
            require (drop && details && drop->isVisible() && details->isVisible() && drop->getWidth() == (size.width == 450 ? 110 : 154)
                         && drop->getHeight() >= 20 && target->getY() == loop->getY()
                         && target->getX() + drop->getRight() <= loop->getX() && overlay && overlay->getY() == loop->getY()
                         && follow->getRight() <= overlay->getX() && details->getHeight() >= 20
                         && overlay->getRight() <= target->getX() + details->getX(),
                     "B target and playback controls occupy separate ordered hit areas");
            require (area.getHeight() >= minHeight && area.getY() - loop->getBottom() >= 4 && view.getLocalBounds().contains (area),
                     "B frame reaches its minimum height: " + juce::String (area.getHeight()));
            const auto* aWindow = view.findChildWithID ("reference-a-window-0");
            require (aWindow && aWindow->isVisible(), "B offers the actual A-window control");
            const auto header = area.withHeight (26);
            require (header.contains (aWindow->getBounds()) && aWindow->getHeight() >= 20
                         && aWindow->getX() > header.getX() && ! aWindow->getBounds().intersects (loop->getBounds()),
                     "B's active A-window control is inside the chart headline, not a separate row");
            require (list && (size.width < 900 ? ! list->isVisible() && area.getWidth() == view.panelArea().getWidth()
                         : list->isVisible() && std::abs (list->getWidth() * 100 - view.panelArea().getWidth() * 42) <= 50
                             && list->getRight() < area.getX()),
                     "150% and 200% have one full-width plot; 300% alone has a 42% non-overlapping list");

            if (size.width == 600)
            {
                // The one song there is reads like any other, from right behind its caption; a set without a chosen song asks for one.
                auto* picker = dynamic_cast<juce::ComboBox*> (song);
                const auto drawnBy = [&] (const reference_ui::State& next) {
                    view.setState (next);
                    text_style::ShownTextLog log;
                    juce::Image pixels (juce::Image::ARGB, view.getWidth(), view.getHeight(), true);
                    juce::Graphics graphics (pixels);
                    view.paintEntireComponent (graphics, true);
                    return log.texts();
                };
                auto one = shownState;
                one.songs.resize (1); one.songFacts.assign (1, {}); one.songFacts[0].prepared = true;
                one.songs[0].label = "One Song"; one.songId = one.songs[0].id;
                const auto named = drawnBy (one);
                require (picker != nullptr && named.contains ("One Song") && ! picker->isEnabled(), "the only song is named in full: " + named.joinIntoString (" | "));
                const auto* name = dynamic_cast<const juce::Label*> (picker->getChildComponent (0));
                require (name != nullptr && name->getX() <= (japanese ? 34 : 54), "and starts where its caption ends: " + juce::String (name != nullptr ? name->getX() : -1));
                auto none = shownState; none.songId = {};
                require (drawnBy (none).contains (japanese ? juce::String::fromUTF8 (u8"選択") : juce::String ("Choose")), "no song chosen yet: the picker says so");
                // The song chosen before belongs to another set: B still plays it, so the picker names it and stays open for a new one.
                auto elsewhere = shownState; elsewhere.songId = "other/x"; elsewhere.songInOtherSet = "Song X";
                const auto other = drawnBy (elsewhere);
                const auto full = japanese ? juce::String::fromUTF8 (u8"別セット：Song X") : juce::String ("Other set: Song X");
                require ((other.contains (full) || other.contains ("Song X")) && picker->isEnabled() && picker->getTooltip().contains (full),
                         "the picker names the song B plays, and never cuts the name for the words before it: " + other.joinIntoString (" | "));
                view.setState (shownState);
            }
            if (size.width == 450)
            {
                auto* picker = dynamic_cast<juce::ComboBox*> (song);
                auto* setPicker = dynamic_cast<juce::ComboBox*> (set);
                require (picker != nullptr && setPicker != nullptr && picker->getHeight() == 24 && role->getHeight() == 24,
                         "compact chart retains the full height of every role and picker");
                const auto prefix = japanese ? juce::String::fromUTF8 (u8"春夏秋冬海山川空") : juce::String ("IndependentSyn");
                const auto caption = japanese ? juce::String::fromUTF8 (u8"曲") : juce::String ("SONG");
                const auto setCaption = japanese ? juce::String::fromUTF8 (u8"セット") : juce::String ("SET");
                require (picker->getTooltip().startsWith (caption + ":") && setPicker->getTooltip().startsWith (setCaption + ":"),
                         "the hidden picker captions and full values remain available on hover");
                juce::Image pixels (juce::Image::ARGB, view.getWidth(), view.getHeight(), true);
                juce::Graphics graphics (pixels);
                text_style::ShownTextLog choices;
                view.paintEntireComponent (graphics, true);
                bool titleRead = false;
                for (const auto& drawn : choices.texts()) titleRead = titleRead || drawn.startsWith (prefix);
                require (titleRead && ! choices.texts().contains (caption) && ! choices.texts().contains (setCaption),
                         "real compact text shows at least 8 Japanese or 14 half-width characters, without a duplicate heading: "
                             + choices.texts().joinIntoString (" | "));
            }
            auto* allMode = dynamic_cast<juce::Button*> (overlay->findChildWithID ("reference-overlay-all"));
            require (allMode && allMode->isVisible(), "B shows ALL in its original mode selector");
            const auto boundsOnPanel = [&] (const juce::Component& child) { return view.getLocalArea (&child, child.getLocalBounds()); };
            const auto allBefore = boundsOnPanel (*allMode);
            allMode->onClick();
            require (view.state().overlay.all && boundsOnPanel (*allMode) == allBefore
                         && view.observationWindowBounds() == area,
                     "switching to ALL keeps the mode and the outer chart fixed");
            for (const auto* id : { "reference-overlay-lines", "reference-overlay-shape", "reference-overlay-all-shape" })
            {
                const auto* style = overlay->findChildWithID (id);
                require (style && style->isVisible() && style->getHeight() >= 20 && area.contains (boundsOnPanel (*style))
                             && ! boundsOnPanel (*style).intersects (allBefore),
                         "ALL style controls stay reachable inside the chart without covering the mode");
            }
            b.followA = true;
            view.setState (b);
            const auto* offset = view.findChildWithID ("reference-offset");
            require (offset && offset->isVisible() == (size.width == 900),
                     "B only places visible offsets on the largest FOLLOW A row");
            b.followA = false;

            auto withRange = shownState;
            withRange.targets.collection.selected.clear();
            withRange.songs.emplace_back (reference_ui::SelectionOption { "song-range", "Synthetic range" });
            withRange.songFacts.resize (2);
            for (auto& fact : withRange.songFacts)
            {
                fact.centersHz = { 90.0, 320.0, 1000.0, 3400.0, 9100.0 };
                fact.lufsI = -18.0; fact.loudnessOffsetLu = 0.0;
                fact.prepared = true;
            }
            withRange.songFacts[0].medianDb = { -25.0f, -28.0f, -31.0f, -35.0f, -39.0f };
            withRange.songFacts[1].medianDb = { -45.0f, -44.0f, -43.0f, -48.0f, -53.0f };
            withRange.aWindowLoudness = -18.0;
            withRange.bSelected = withRange.transportPlaying = withRange.audibleHeard = withRange.referenceWraps = true;
            withRange.audibleComparisonSlot = 3;
            withRange.audibleSongId = withRange.songId;
            withRange.appliedGainDb = 0.0;
            withRange.songFacts[0].part = reference_audition::CuePart::chorus;
            withRange.songFacts[0].partStartSeconds = 72.0;
            withRange.songFacts[0].partEndSeconds = 100.0;
            const auto checkRange = [&] (bool expected, bool unmatched = false)
            {
                juce::Image pixels (juce::Image::ARGB, view.getWidth(), view.getHeight(), true);
                juce::Graphics graphics (pixels);
                text_style::ShownTextLog labels;
                view.paintEntireComponent (graphics, true);
                if (unmatched)
                    require (labels.texts().contains (text_style::shownText ("LEVEL NOT MATCHED")),
                             "a missing applied gain still labels the selected trace unmatched");
                const auto rangeText = reference_ui::chartFirstAudibleB (view.state());
                require (rangeText.isNotEmpty() && labels.texts().contains (rangeText),
                         "B paints the full audible loop wording with and without the legend at " + juce::String (size.width));
                require (labels.texts().contains (text_style::shownText (reference_ui::targetRangeLegend)) == expected
                         && view.observationWindowBounds().getHeight() >= minHeight,
                         "B's grey band always carries a complete legend without reducing the frame: "
                         + juce::String (size.width) + " / " + labels.texts().joinIntoString (" | "));
            };
            view.setState (withRange); checkRange (true);
            withRange.appliedGainDb = std::numeric_limits<double>::quiet_NaN();
            view.setState (withRange); checkRange (true, true);
            withRange.appliedGainDb = 0.0;
            withRange.songs.pop_back(); withRange.songFacts.pop_back();
            view.setState (withRange); checkRange (false);
        }
}
}
