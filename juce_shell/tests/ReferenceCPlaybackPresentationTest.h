#pragma once

#include "ReferenceGuideContractTest.h"
#include "ReferenceADirectionTest.h"
#include "ReferenceStatusLineTest.h"
#include "ReferenceStatusFitTest.h"
#include "ReferenceCheckPageTest.h"

namespace hypha::tests
{
inline void verifyReferenceCPlaybackPresentation()
{
    using namespace reference_guide_contract;
    {
        auto state = named ("ready");
        state.separateComparisons = state.blindLargeScreen = true;
        state.comparisonSlot = 2; state.candidateName = "Song A"; state.checkId = "test/a";
        state.cuePart = reference_audition::CuePart::chorus;
        state.cueStartSeconds = 130; state.cueEndSeconds = 156; state.cueLoops = true;
        reference_ui::Component panel;
        panel.setPresentationContext (presentation::forEditor (900, 600));
        panel.setSize (888, 470);
        const auto show = [&] { panel.setState (state); return panel.checkNowCandidates().joinIntoString ("|"); };
        {
            const i18n::ScopedLanguage language (i18n::Language::english);
            require (show() == "Next on C: Song A, chorus 2:10-2:36, looped|Next on C: chorus 2:10-2:36, looped",
                     "C now summarizes the configured cue even when A is audible; no unmeasured comparison");
            auto a = std::make_shared<reference_audition::KirinSpectrumWindow>();
            a->frames = 260; a->centersHz = { 1000.0 }; a->medianDb = { -20.0f };
            state.aKirin = a; state.cueKirin = a;
            require (show().startsWith ("Next on C: Song A, chorus 2:10-2:36, looped  /  Compared: C's chorus and A's last 26 s"),
                     "C now includes the measured A window separately from playback");
            state.song.shown = true; state.song.aSlots = 1740;
            require (show().contains ("Compared: C's whole song and A from the start 2:54"),
                     "SONG changes the measurement scope, not which part C is configured to play");
            state.listeningChecks.insert ("test");
            require (! show().contains ("Compared:"), "C now does not show a measurement for a Listening Check");
            state.listeningChecks.clear(); state.song = {}; state.aKirin.reset(); state.cueKirin.reset();
            state.cueLoops = false;
            require (! show().contains ("looped"), "C now does not claim a one-shot cue loops");
            state.followA = true; state.followOffsetSeconds = 0.1;
            require (show().startsWith ("Next on C: Song A, the whole song from A's position +0.10 s"),
                     "C now describes FOLLOW A and its configured offset, not the comparison cue");
        }
        {
            const i18n::ScopedLanguage language (i18n::Language::japanese);
            require (show().startsWith (juce::String::fromUTF8 (u8"次のC：Song Aの曲全体をAの位置から +0.10 s")),
                     "the C playback summary is written in Japanese without translating the song title");
            state.followA = false;
            state.cueLoops = true;
            require (show() == juce::String::fromUTF8 (u8"次のC：Song Aのサビ 2:10-2:36を繰り返し|次のC：サビ 2:10-2:36を繰り返し"),
                     "both Japanese width variants preserve the source, range and loop fact");
            state.cueLoops = false;
            require (!show().contains (juce::String::fromUTF8 (u8"繰り返し")),
                     "the Japanese one-shot summary does not claim a loop");
        }
        {
            const i18n::ScopedLanguage language (i18n::Language::english);
            state.audibleComparisonSlot = 2; state.bSelected = state.transportPlaying = state.audibleHeard = true;
            require (show().startsWith ("C plays Song A, "), "while C is heard the summary says what C plays");
            for (auto* missing : { &state.audibleHeard, &state.transportPlaying, &state.bSelected })
            {
                *missing = false; // pages still come in after a seek, the DAW stopped, or C only waits: A is what sounds
                require (show().startsWith ("Next on C: Song A, "), "C that is not in the output yet is not said to play");
                *missing = true;
            }
            state.audibleComparisonSlot = 0; state.bSelected = state.transportPlaying = state.audibleHeard = false;
        }
        state.blindPhase = reference_ui::BlindPhase::active;
        require (show().isEmpty(), "C now never discloses configured material while Blind is active");
    }
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        auto state = a_direction::checkState();
        state.presets = { { "set-a", "Mastering" }, { "set-b", "Other" } };
        state.presetId = "set-a";
        state.viewBindings = { "spectrum_full" };
        reference_ui::Component panel;
        panel.setVisible (true);
        panel.setPresentationContext (presentation::forEditor (600, 400));
        panel.setSize (588, 336);
        panel.setState (state);
        text_style::ShownTextLog log;
        juce::Image image (juce::Image::ARGB, 588, 336, true);
        juce::Graphics graphics (image);
        panel.paintEntireComponent (graphics, true);
        const auto expectedSet = language == i18n::Language::japanese ? juce::String::fromUTF8 (u8"セット") : juce::String ("SET");
        auto* preset = panel.findChildWithID ("reference-preset");
        require (preset != nullptr && preset->isVisible() && ! preset->getBounds().isEmpty(),
                 "200% C has an active nonempty SET picker");
        require (log.texts().contains (expectedSet), "the SET caption is actually painted in the whole C page");
        {
            // ShownTextLog captures the input bounds in the painter's local
            // coordinates, not the Graphics transform from its parent panel.
            text_style::ShownTextLog pickerLog;
            juce::Image single (juce::Image::ARGB, preset->getWidth(), preset->getHeight(), true);
            juce::Graphics pickerGraphics (single);
            preset->paintEntireComponent (pickerGraphics, true);
            const auto setText = pickerLog.texts().indexOf (expectedSet);
            require (setText >= 0, "the active picker itself paints the exact SET caption");
            const auto area = pickerLog.areas()[static_cast<size_t> (setText)];
            auto context = presentation::forEditor (600, 400);
            context.referenceCheck = true;
            const auto font = displayTextFont (expectedSet, context, typography::TextRole::unit, typography::Composition::information);
            require (preset->getLocalBounds().toFloat().contains (area)
                     && text_style::shownWidth (font, expectedSet, text_style::LabelPolicy::fixed) <= area.getWidth(),
                     "the picker contains the entire SET caption in both languages");
        }
        require (! log.texts().contains (text_style::shownText ("CHECK SET")),
                 "200% C does not duplicate the inside name as an outside CHECK SET heading");
        require (! log.texts().contains (text_style::shownText ("PRESET")),
                 "200% C does not show the legacy PRESET heading");
        const auto lead = language == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"次のC：") : juce::String ("Next on C: ");
        require (std::any_of (log.texts().begin(), log.texts().end(), [&lead] (const auto& line) { return line.startsWith (lead); }),
                 "200% C shows the configured playback summary in both languages");
        const auto caption = language == i18n::Language::japanese
            ? i18n::tr ("Band level difference  A - C (dB, level-matched)") : juce::String ("Band level difference  A - C (dB, level-matched)");
        const auto marker = log.texts().indexOf (caption);
        require (marker >= 0 && panel.observationWindowBounds().toFloat().contains (log.areas()[static_cast<size_t> (marker)]),
                 "200% C places its A - C band values inside the graph bounds");

        std::vector<juce::Rectangle<int>> earlier;
        for (const auto* id : { "reference-match", "reference-loop", "reference-follow-a", "reference-compare" })
        {
            const auto* control = panel.findChildWithID (id);
            require (control != nullptr && control->isVisible() && ! control->getBounds().isEmpty(),
                     "200% C exposes MATCH, LOOP, FOLLOW A and CUE/SONG in the compact arrangement");
            for (const auto& bounds : earlier)
                require (! control->getBounds().intersects (bounds), "the four 200% C controls do not overlap");
            earlier.push_back (control->getBounds());
        }
        const auto* version = panel.findChildWithID ("reference-version");
        require (version != nullptr && ! version->isVisible(), "200% C never exposes the V selector");
        const auto graph = panel.observationWindowBounds();
        require (graph.getHeight() >= 96, "200% C spectrum has at least 96 pixels for its graph");
        for (const auto& control : earlier) require (! control.intersects (graph), "200% C graph and controls do not overlap");
    }
    verifyReferenceStatusLine();
    verifyReferenceStatusFits();
    verifyReferenceCheckPage();
    {
        auto state = named ("ready");
        state.separateComparisons = true; state.comparisonSlot = 2; state.blindLargeScreen = true;
        state.checks = { { "one/a", "One  /  Song A" }, { "one/b", "One  /  Song B" },
                         { "two/c", "Two  /  Song A" }, { "two/d", "Two  /  Song B" },
                         { "three/e", "Three  /  Song A" } };
        state.checks[0].sourceIdentityKey = state.checks[2].sourceIdentityKey = state.checks[4].sourceIdentityKey = "source-a";
        state.checks[1].sourceIdentityKey = state.checks[3].sourceIdentityKey = "source-b";
        state.checkId = "one/b"; state.song.chosen = true;
        reference_ui::Component panel; panel.setVisible (true);
        double now = 1.0; panel.checkChangeClock = [&] { return now; };
        panel.setPresentationContext (presentation::forEditor (900, 600)); panel.setSize (888, 470); panel.setState (state);
        auto* chooser = dynamic_cast<juce::ComboBox*> (panel.findChildWithID ("reference-check-choice"));
        require (chooser != nullptr, "Check selector exists");
        juce::String chosen; panel.onSelectCheck = [&] (const juce::String& id) { chosen = id; };
        chooser->setSelectedId (2, juce::sendNotificationSync);
        require (chosen == "two/d" && panel.state().song.chosen, "Check changes preserve source identity and SONG");
        state.checkId = chosen; panel.setState (state);
        chooser->setSelectedId (3, juce::sendNotificationSync);
        state.checkId = chosen; panel.setState (state);
        require (chosen == "three/e", "missing source picks first available song");
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        for (const int width : { 300, 375, 450, 600, 900 })
        {
            const i18n::ScopedLanguage scoped (language);
            panel.setPresentationContext (presentation::forEditor (width, width * 2 / 3));
            panel.setSize (width - 12, width * 2 / 3 - 64);
            const auto notice = language == i18n::Language::japanese
                ? juce::String::fromUTF8 (u8"Song Bはこのチェックにありません。CはSong Aを使用します")
                : juce::String ("Song B is not in this Check; C now uses Song A");
            for (auto elapsed : { 0.0, 6000.0, 6100.0 })
            {
                now = 1.0 + elapsed;
                panel.setState (state);
                const auto text = panel.statusTextLayout (panel.footerStatusStrip().getLocalBounds());
                require (text.line.text.contains (notice) == (elapsed <= 6000.0),
                         "Check fallback states both song names through exactly six seconds and then expires");
            }
            const auto area = panel.footerStatusStrip().getLocalBounds();
            const auto regular = panel.statusTextLayout (area).line.text;
            require (regular.isNotEmpty() && regular == reference_ui::referenceStatusLine (panel.state(), false).text,
                     "expiry restores the ordinary idle C status");
            auto heard = state;
            heard.bSelected = heard.audibleHeard = heard.transportPlaying = true;
            heard.audibleComparisonSlot = 2;
            heard.originalAudition = true;
            panel.setState (heard);
            const auto playing = panel.statusTextLayout (area).line.text;
            require (playing.contains ("ORIGINAL LEVEL") && ! playing.contains (notice),
                     "expiry restores the heard C level summary");
            heard.peakShortfallDb = 1.75;
            now = 50.0;
            panel.setState (heard);
            const auto priority = panel.statusTextLayout (area).line.text;
            require (priority.indexOf ("PEAK LIMIT") >= 0 && priority.indexOf ("PEAK LIMIT") < priority.indexOf (notice),
                     "song fallback notice never leads an existing C peak-limit warning");
        }
    }
}
}
