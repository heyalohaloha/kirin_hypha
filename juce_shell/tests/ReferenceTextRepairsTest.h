#pragma once
#include <memory>
#include "ReferenceADirectionTest.h"
#include "ReferenceHeaderFitTest.h"
#include "ReferenceVersionStopTextTest.h"
#include "../src/HyphaReferenceDisplayText.h"
#include "../src/HyphaReferenceGainText.h"
#include "../src/HyphaReferenceNotices.h"

#include <tuple>

namespace hypha::tests::reference_text_repairs
{
using reference_guide_contract::require;

inline void sizePanel (reference_ui::Component& panel, int width, int height)
{
    const auto viewport = observatory::displayViewport (width, height);
    require (viewport.width == 900 && viewport.height == 600,
             "every Inspection magnification retains the contracted logical text layout");
    const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
    auto& shell = *shellHeap;
    shell.setSize (viewport.width, viewport.height); shell.setDomain (observatory::Domain::reference);
    shell.setExternalAnalysisBodyActive (true);
    panel.setVisible (true); panel.setPresentationContext (presentation::forEditor (viewport.width, viewport.height));
    panel.setSize (shell.analysisBodyBounds().getWidth(), shell.analysisBodyBounds().getHeight());
}

inline std::vector<observatory::EditorSize> inspectionSizes()
{
    std::vector<observatory::EditorSize> sizes {{900, 600}};
    for (const float dpi : {1.0f, 1.25f, 1.5f, 2.0f})
        for (int index = 0; index < 16; ++index)
        {
            const auto size = observatory::magnifiedStep (dpi, index);
            if (size.width == 0) break;
            if (std::none_of (sizes.begin(), sizes.end(), [&] (const auto& item) { return item.width == size.width; }))
                sizes.push_back (size);
        }
    return sizes;
}

inline reference_ui::State bState()
{
    auto state = a_direction::checkState();
    state.comparisonSlot = 3; state.blindLargeScreen = true;
    state.songSets = {{"set", "Reference set"}}; state.songSetId = "set";
    state.songs = {{"one/one/one", "First source"}, {"two/two/two", "Second source"}};
    state.songId = state.songs.front().id;
    for (int n = 0; n < 2; ++n)
    {
        reference_ui::SongFact fact;
        fact.prepared = true; fact.lufsI = -22;
        fact.centersHz = state.aKirin->centersHz; fact.medianDb = state.aKirin->medianDb;
        fact.part = reference_audition::CuePart::chorus;
        fact.partStartSeconds = 62; fact.partEndSeconds = 84;
        state.songFacts.push_back (fact);
    }
    state.aWindowLoudness = -16.1;
    state.referenceReady = state.referenceArmable = true;
    state.referenceStep = reference_ui::SourceStep::ready;
    return state;
}

inline void requireWhole (const juce::StringArray& drawn, const juce::String& text)
{
    const auto expected = text_style::shownText (text);
    require (drawn.contains (expected), "complete visible text: " + expected + "\n  drew: " + drawn.joinIntoString (" | "));
}

inline void requireChartFirstFrequencyAxis (const juce::StringArray& drawn)
{
    for (const auto* tick : { "50", "100", "200", "500", "1k", "2k", "5k", "10k" }) requireWhole (drawn, tick);
    require (! drawn.contains (text_style::shownText ("20 Hz - 20 kHz")), "chart-first B has a real frequency axis");
}

inline void verifyAudibleGainReadout()
{
    const i18n::ScopedLanguage scoped (i18n::Language::english);
    for (const int audible : { 1, 3 })
    for (const int viewed : { 1, 3 })
    {
        auto state = bState();
        state.comparisonSlot = viewed; state.audibleComparisonSlot = audible;
        state.bSelected = state.transportPlaying = true;
        state.auditionBuffered = true; state.audibleHeard = false;
        state.appliedGainDb = 2.7; state.action = {}; state.actionText.clear();
        state.status = "READY";
        reference_ui::Component panel; sizePanel (panel, 900, 600);
        panel.setStatusInFooter (true);
        const juce::Rectangle<int> strip (0, 0, 800, 40);
        const auto read = [&] {
            panel.setState (state);
            panel.footerStatusStrip().setBounds (strip);
            panel.footerStatusStrip().resized();
            return panel.statusTextLayout (strip);
        };
        auto row = read();
        require (row.gain.isEmpty() && row.line.text.contains ("LOADING"),
                 "prefetched pages without audible output show loading and no applied gain");
        state.audibleHeard = true;
        row = read();
        require (row.gain.isNotEmpty() && row.gain.contains ("2.7"),
                 "audible reference output shows its applied gain");
        state.auditionBuffered = false; state.audibleHeard = false;
        row = read();
        require (row.gain.isEmpty() && (viewed == audible ? row.line.text.contains ("LOADING")
                                                       : row.line.text.contains ("A PLAYING")),
                 "page starvation returns to A and hides the reference gain");
        state.auditionBuffered = true; state.audibleHeard = true;
        row = read();
        require (row.gain.isNotEmpty() && row.gain.contains ("2.7"),
                 "the applied gain returns when reference output is heard again");
    }
}

inline void verifyApprovalPreview()
{
    auto state = bState();
    state.action = {reference_ui::ActionKind::lowerAAndPlay, {3, -5.5, "bound-source", 7, 9}};
    reference_ui::Component panel; sizePanel (panel, 900, 600); panel.setState (state);
    auto* list = dynamic_cast<reference_ui::SongList*> (panel.findChildWithID ("reference-song-list"));
    require (list && list->rows().size() >= 2, "the actual B list has both independent sources");
    require (std::abs (list->rows()[0].gainDb - 5.5) < 1.0e-9,
             "the selected MATCH remains bound to the offered A window");
    requireWhole (a_direction::drawnTexts (panel), "A " + reference_ui::gainText (-5.5));
    require (std::abs (list->rows()[1].gainDb - 5.9) < 1.0e-9, "other sources retain their current MATCH preview");
    state.heldAttenuationDb = -2; panel.setState (state);
    require (std::abs (list->rows()[0].gainDb - 3.5) < 1.0e-9, "MATCH retains the existing lowered-A display basis");
    state.action.offer.slot = 2; panel.setState (state);
    require (! std::isfinite (list->rows()[0].lowerAOfferDb), "a C offer never labels the B source");
    require (std::abs (list->rows()[0].gainDb - 3.9) < 1.0e-9, "an offer for C never changes B's preview");
    state.bSelected = state.audibleHeard = true; state.audibleComparisonSlot = 3; state.appliedGainDb = 1.2; state.audibleSongId = state.songId;
    state.action.offer.slot = 3; panel.setState (state);
    require (std::abs (list->rows()[0].gainDb + 0.8) < 1.0e-9, "a playing source still shows its actual applied gain");

    // LOWER A must not displace what is heard or duplicate the list's MATCH.
    {
        auto offer = bState();
        offer.transportPlaying = offer.bSelected = offer.audibleHeard = true;
        offer.audibleComparisonSlot = 3;
        offer.tracking = reference_audition::TrackingState::following;
        offer.appliedGainDb = 1.0;
        offer.peakShortfallDb = 4.3;
        offer.gainLimited = true;
        offer.audibleSongId = offer.songId;
        offer.referenceWraps = true;
        offer.action = {reference_ui::ActionKind::lowerAAndPlay, {3, -4.3, "bound-source", 7, 9}};
        offer.actionText = "LOWER A 4.3 dB";
        const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
        auto& shell = *shellHeap;
        shell.setSize (900, 600); shell.setDomain (observatory::Domain::reference);
        const auto place = shell.statusStripBounds();
        const juce::Rectangle<int> strip (0, 0, place.getWidth(), place.getHeight());
        reference_ui::Component footerPanel;
        sizePanel (footerPanel, 900, 600);
        footerPanel.setStatusInFooter (true);
        const juce::String amount ("4.3 dB UNDER A");
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        {
            const i18n::ScopedLanguage scoped (language);
            for (const bool follow : {false, true})
            {
                offer.followA = follow;
                footerPanel.setState (offer);
                footerPanel.footerStatusStrip().setBounds (strip);
                footerPanel.footerStatusStrip().resized();
                const juce::String detail = follow ? "B FOLLOWS A" : "B CHORUS 1:02-1:24 LOOP";
                const auto readout = footerPanel.statusTextLayout (strip);
                require (readout.line.text == amount + "  /  " + detail,
                         "LOWER A says the shortfall first and the really audible B playback next: " + readout.line.text);
                const auto localAmount = text_style::shownText (amount);
                require (readout.text.startsWith (localAmount) && readout.gain.isEmpty(),
                         "the footer keeps the whole shortfall and gives its duplicate gain width back");
                require (footerPanel.statusTextLayout (strip.withWidth (180)).text == localAmount,
                         "narrower space drops the second segment, never the shortfall");
                if (follow && language == i18n::Language::japanese)
                    require (text_style::shownText (detail) == juce::String::fromUTF8 (u8"B：Aの位置"),
                             "the new English FOLLOW status has the exact Japanese reason");
                const std::unique_ptr<observatory::View> shell200Heap (new observatory::View(observatory::Role::post));
                auto& shell200 = *shell200Heap;
                shell200.setSize (600, 400); shell200.setDomain (observatory::Domain::reference);
                shell200.setExternalAnalysisBodyActive (true);
                reference_ui::Component panel200;
                shell200.addAndMakeVisible (panel200);
                panel200.setPresentationContext (presentation::forEditor (600, 400));
                panel200.setBounds (shell200.analysisBodyBounds());
                panel200.setState (offer);
                auto& row200 = panel200.footerStatusStrip();
                const auto text200 = panel200.statusTextLayout (row200.getLocalBounds());
                require (row200.isVisible() && text200.gain.isEmpty()
                    && text200.text == text_style::shownText (amount + "  /  " + detail),
                         "at 200% LOWER A leaves space for the full playback/shortfall, no clipped MATCH readout: " + text200.text);
                const auto visibleAmount = language == i18n::Language::japanese
                    ? juce::String::fromUTF8 (u8"音量がAより4.3 dB小さい") : juce::String ("LEVEL 4.3 dB UNDER A");
                const auto footerDrawn = a_direction::drawnTexts (row200);
                require (footerDrawn.contains (visibleAmount)
                     && ! footerDrawn.joinIntoString ("|").contains (u8"AよりLEVEL"),
                         "visible chart-first footer labels the B-to-A loudness shortfall wholly in its own language");
                auto ordinary200 = offer;
                ordinary200.action = {}; ordinary200.actionText = {};
                panel200.setState (ordinary200);
                require (panel200.statusTextLayout (row200.getLocalBounds()).gain.isNotEmpty(),
                         "without the button, 200% B retains the existing gain");
            }
            auto noButton = offer;
            noButton.action = {}; noButton.actionText = {};
            footerPanel.setState (noButton);
            footerPanel.footerStatusStrip().setBounds (strip);
            footerPanel.footerStatusStrip().resized();
            require (footerPanel.statusTextLayout (strip).gain.isNotEmpty(), "B without LOWER A retains the current footer gain");
        }
        auto other = offer;
        other.audibleHeard = false;
        require (reference_ui::referenceStatusLine (other).text == "LOADING B AT PLAYHEAD / KEEP PLAYING",
                 "unheard B reports loading before the shortfall");
        other.audibleHeard = true;
        other.comparisonSlot = other.audibleComparisonSlot = 1;
        other.versionPlaying = "Synthetic v1"; other.versionPositioning = "Synthetic v2";
        require (reference_ui::referenceStatusLine (other).text == amount + "  /  V plays Synthetic v1; positioning Synthetic v2",
                 "LOWER A names the V that plays, not the V being positioned");
        other.comparisonSlot = other.audibleComparisonSlot = 2;
        require (reference_ui::referenceStatusLine (other).text == amount, "C does not get B/V's additional footer detail");
    }

    // The list's loudness window and the chart's spectral window are not the same.
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        if (language == i18n::Language::japanese)
            require (i18n::translate ("A ALL 5:55", language) == juce::String::fromUTF8 (u8"Aの全体 5:55"),
                     "the follow-only list label has an actual Japanese translation");
        auto window = bState();
        window.aKirin = ::hypha::tests::kirinWindow (0.0f, { -20.0, -14.0, -18.0, -30.0 }, 100);
        for (const auto& [follow, seconds, expected] : {
                 std::tuple { false, 355, "A LAST 355 s" }, std::tuple { true, 355, "A ALL 5:55" },
                 std::tuple { true, 60, "A ALL 1:00" }, std::tuple { true, 59, "A LAST 59 s" },
                 std::tuple { true, 355, "A ALL 5:55" }, std::tuple { false, 355, "A LAST 355 s" } })
        {
            window.followA = follow;
            window.aWindowBlocks = 10 * seconds;
            panel.setState (window);
            const auto drawn = a_direction::drawnTexts (panel);
            requireWhole (drawn, expected);
            requireWhole (drawn, "A LAST 10 s");
        }
    }
}

inline void verifyLegends (bool check)
{
    if (check) verifyRegularHeaderSizes();
    for (auto language : {i18n::Language::english, i18n::Language::japanese})
    {
        i18n::ScopedLanguage scoped (language);
        for (const auto& preset : inspectionSizes())
        {
            reference_ui::Component panel; sizePanel (panel, preset.width, preset.height);
            auto state = check ? a_direction::checkState() : bState();
            state.blindLargeScreen = true;
            if (check)
            {
                state.cuePart = reference_audition::CuePart::chorus;
                state.viewBindings = {"spectrum_full", "spectrum_low"};
                state.aWindowLoudness = state.cueLoudness = std::numeric_limits<double>::quiet_NaN();
            }
            panel.setState (state);
            const auto drawn = a_direction::drawnTexts (panel);
            if (check)
            {
                verifyHeaderLayouts (panel, state);
                requireWhole (drawn, "SPECTRUM");
                require (! drawn.contains (text_style::shownText ("LOW FREQUENCY")), "the second view starts closed");
                for (const auto& text : {"A LAST 30 s", "C CHORUS", "LEVEL NOT MATCHED"}) requireWhole (drawn, text);
                auto* details = dynamic_cast<juce::Button*> (panel.findChildWithID ("reference-check-details"));
                require (details && details->isVisible(), "C details opens its additional view");
                details->onClick();
                requireWhole (a_direction::drawnTexts (panel), "LOW FREQUENCY");
            }
            else
            {
                requireWhole (drawn, "TARGET RANGE");
                requireWhole (drawn, "B CHORUS");
                state.songFacts.front().part = reference_audition::CuePart::loudest;
                panel.setState (state);
                const auto longer = a_direction::drawnTexts (panel);
                requireWhole (longer, "B LOUDEST 30 s");
                requireWhole (longer, "TARGET RANGE");
            }
        }
    }
}

inline void verifyCMatchFit()
{
    for (auto language : {i18n::Language::english, i18n::Language::japanese})
    {
        i18n::ScopedLanguage scoped (language);
        for (const auto& preset : inspectionSizes())
        {
            reference_ui::Component panel; sizePanel (panel, preset.width, preset.height);
            auto state = a_direction::checkState(); state.blindLargeScreen = true;
            state.cueLoudness = -22; state.aWindowLoudness = -16.3;
            state.aWindowBlocks = state.aWindowNeededBlocks = 300;
            panel.setState (state);
            const auto drawn = a_direction::drawnTexts (panel);
            auto* match = panel.findChildWithID ("reference-match");
            require (match && match->isVisible() && ! drawn.contains (text_style::shownText (reference_ui::matchReadout (state))),
                     "C keeps MATCH reachable without duplicating its gain beside the status line");
        }
    }
}

inline void verifyCLimitNoticeFits()
{
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const auto size : observatory::sizePresets)
        {
            const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
            auto& shell = *shellHeap;
            shell.setSize (size.width, size.height); shell.setDomain (observatory::Domain::reference);
            shell.setExternalAnalysisBodyActive (true);
            reference_ui::Component panel;
            panel.setVisible (true); panel.setPresentationContext (presentation::forEditor (size.width, size.height));
            panel.setSize (shell.analysisBodyBounds().getWidth(), shell.analysisBodyBounds().getHeight());
            auto state = a_direction::checkState();
            state.viewBindings = { "dynamics" };
            state.blindLargeScreen = size.density == observatory::Density::inspection;
            state.bSelected = state.audibleHeard = true;
            state.audibleComparisonSlot = state.comparisonSlot = 2;
            state.tracking = reference_audition::TrackingState::fixed;
            state.appliedGainDb = 3.3; state.peakShortfallDb = 5.8;
            state.action = { reference_ui::ActionKind::lowerAAndPlay, { 2, -9.1, "source", 1, 1 } };
            state.actionText = "LOWER A 9.1 dB";
            if (size.width == 300)
            {
                // Keep the same selection, buffered pages and offer until C is actually heard.
                auto loading = state;
                loading.audibleHeard = false;
                panel.setState (loading);
                const auto pending = panel.statusTextLayout (panel.footerStatusStrip().getLocalBounds()).line;
                require (pending.kind == reference_ui::StatusKind::waiting
                         && pending.text == "LOADING C AT PLAYHEAD / KEEP PLAYING",
                         "100% waits for C output before reporting its limit: " + pending.text);
            }
            panel.setState (state);
            const auto log = a_direction::drawnTexts (panel);
            const auto full = text_style::shownText (reference_ui::referenceStatusLine (state).text);
            const auto split = full.indexOfChar (juce::juce_wchar (0x3002));
            const auto englishSplit = full.indexOf (". ");
            const int end = split >= 0 ? split + 1 : englishSplit + 1;
            if (size.width == 300)
            {
                const auto brief = text_style::shownText ("C LIMIT +3.3 dB / 5.8 dB BELOW A");
                require (log.contains (brief),
                         "100% shows the limit and shortfall in one line: " + log.joinIntoString (" | "));
                const juce::String explanation ("C raised to its +3.3 dB limit. Level still 5.8 dB below A");
                require (panel.statusLineWhole() == explanation && panel.footerStatusStrip().getTooltip() == explanation,
                         "100% keeps the full C limit explanation on hover: " + panel.statusLineWhole());
            }
            else if (size.width == 600 || size.width == 900)
            {
                const auto summary = language == i18n::Language::japanese
                    ? juce::String::fromUTF8 (u8"Cの音量は+3.3 dBが上限（Aより5.8 dB小さい）")
                    : juce::String ("C level at its +3.3 dB limit (5.8 dB below A)");
                const auto* action = panel.footerStatusStrip().findChildWithID ("reference-action");
                require (log.contains (summary) && action != nullptr && action->getHeight() >= (size.width == 600 ? 21 : 24),
                         "C displays the complete one-row limit notice and full-height approval: " + log.joinIntoString (" | "));
            }
            else
                require (log.contains (full) || (end > 0 && log.contains (full.substring (0, end))
                    && log.contains (full.substring (end).trimStart())),
                    "C's limit and shortfall are shown whole at " + juce::String (size.width) + ": " + log.joinIntoString (" | "));
            requireWhole (log, "LOWER A 9.1 dB TO LISTEN");
            if (size.width == 600)
            {
                const auto chartWithNotice = panel.observationWindowBounds().getHeight();
                state.action = {}; state.actionText.clear(); panel.setState (state);
                require (chartWithNotice > 0 && chartWithNotice >= panel.observationWindowBounds().getHeight(),
                         "C's extra notice keeps enough room for its chart at 200%");
            }
        }
    }
}

inline void verifyOnsetMeaning()
{
    for (auto language : {i18n::Language::english, i18n::Language::japanese})
    {
        i18n::ScopedLanguage scoped (language);
        auto state = a_direction::checkState(); state.blindLargeScreen = true;
        state.viewBindings = {"transient"};
        auto timeline = std::make_shared<reference_audition::VisualTimeline>();
        timeline->binding.matchWindowBlocks = 300; timeline->aTickChannels = 2;
        auto ticks = std::make_shared<std::vector<KirinReferenceVisualBin>>();
        for (int i = 0; i < 300; ++i) ticks->push_back (a_direction::smallBin (i));
        timeline->aTicks = ticks; state.visualTimeline = timeline;
        auto measured = a_direction::largeMeasurement();
        for (size_t i = 0; i < measured->transient->onsetStrengthQ15.size(); ++i)
            measured->transient->onsetStrengthQ15[i] = i % 4 == 0 ? 23920 : 0;
        state.cueMeasurement = measured;
        reference_ui::Component panel; sizePanel (panel, 900, 600); panel.setState (state);
        const auto drawn = a_direction::drawnTexts (panel);
        const auto title = drawn.indexOf (text_style::shownText ("ONSET (RISE PER HOP)"));
        require (title >= 0, "the onset fixture really reaches the rendered metric");
        const auto median = text_style::shownText ("MEDIAN");
        bool labelled = false;
        for (int i = title + 1; i < drawn.size(); ++i) labelled |= drawn[i] == median;
        require (labelled, "the onset number names its median while its bar shows a range");
    }
}

inline void verifyCueLabels()
{
    auto state = a_direction::checkState();
    state.cuePart = reference_audition::CuePart::chorus;
    state.cueId = "automatic-cue"; state.cueLabel = "Chorus candidate";
    state.cues = {{state.cueId, state.cueLabel}, {"authored-cue", "Bridge focus"}};
    state.checkId = "authored-check/song";
    state.checkLabel = juce::String::fromUTF8 (u8"低域の確認");
    state.checks = {{state.checkId, state.checkLabel}};
    reference_ui::prepareDisplayNames (state, i18n::Language::japanese);
    require (state.cueLabel == i18n::translate ("C CHORUS", i18n::Language::japanese)
        && state.cues.front().label == state.cueLabel, "an automatic chorus uses the existing Japanese C part label");
    require (state.cues.back().label == "Bridge focus" && state.checkLabel == juce::String::fromUTF8 (u8"低域の確認"),
             "authored Cue names and Japanese Check names supplied by Kirin OS stay intact");
    auto loudest = a_direction::checkState();
    loudest.cuePart = reference_audition::CuePart::loudest;
    loudest.cueId = "automatic-cue"; loudest.cueLabel = "Loudest 30 s";
    loudest.cues = {{loudest.cueId, loudest.cueLabel}, {"authored-cue", "Bridge focus"}};
    auto english = loudest;
    reference_ui::prepareDisplayNames (loudest, i18n::Language::japanese);
    reference_ui::prepareDisplayNames (english, i18n::Language::english);
    const auto name = juce::String::fromUTF8 (u8"最も大きい30秒");
    require (loudest.cueLabel == name && loudest.cues.front().label == name && loudest.cues.back().label == "Bridge focus"
                 && english.cueLabel == "Loudest 30 s", "the automatic loudest 30 s is named in the language of the screen");
}
inline void exportSnapshots (const juce::File& directory)
{
    require (directory.createDirectory().wasOk(), "create the requested layout evidence directory");
    exportHeaderSnapshots (directory.getChildFile ("c-headers"), inspectionSizes());
    verifyVersionStopPage (directory.getChildFile ("v-stops"));
    for (auto language : {i18n::Language::english, i18n::Language::japanese})
    {
        i18n::ScopedLanguage scoped (language);
        for (const auto& preset : inspectionSizes())
        {
            if (preset.width != 900) continue;
            for (int scene = 0; scene < 3; ++scene)
            {
                auto state = scene == 0 ? bState() : a_direction::checkState();
                state.blindLargeScreen = true;
                if (scene == 0) state.songFacts.front().part = reference_audition::CuePart::loudest;
                if (scene == 1)
                {
                    state.viewBindings = {"spectrum_full", "spectrum_low"};
                    state.cuePart = reference_audition::CuePart::chorus;
                    state.cueLoudness = state.aWindowLoudness = std::numeric_limits<double>::quiet_NaN();
                }
                if (scene == 2) { state.cueLoudness = -22; state.aWindowLoudness = -16.3; }
                reference_ui::Component panel; sizePanel (panel, preset.width, preset.height); panel.setState (state);
                juce::Image image (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
                juce::Graphics g (image); panel.paintEntireComponent (g, true);
                auto file = directory.getChildFile ((language == i18n::Language::japanese ? "ja-" : "en-")
                    + juce::String (preset.width) + "-" + juce::String (scene) + ".png");
                auto output = file.createOutputStream();
                require (output && juce::PNGImageFormat().writeImageToStream (image, *output), "write native text layout evidence");
            }
        }
    }
}

}
