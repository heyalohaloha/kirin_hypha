#pragma once
#include <memory>
#include "ReferenceJapaneseScreenTextTest.h"
#include "ReferenceADirectionTest.h"
#include "../src/HyphaReferencePendingUI.h"
#include "../src/HyphaAfterTailWait.h"

namespace hypha::tests::reference_text_repairs
{
inline void verifyVersionStopPage (const juce::File& images = {})
{
    using reference_guide_contract::require;
    if (images != juce::File {}) require (images.createDirectory().wasOk(), "create V stop image evidence");
    auto state = a_direction::checkState();
    state.comparisonSlot = 1; state.versionReady = false; state.bSelected = false; state.blindLargeScreen = true;
    state.versionStep = reference_ui::SourceStep::aligning;
    state.pendingAudition = {1, reference_audition::PendingAuditionView::Stage::sourceChanged,
                             "reference_alignment_content_changed"};
    for (const auto* code : {"reference_alignment_content_changed", "reference_source_changed",
                             "reference_selection_changed", "reference_source_contract_rejected"})
    {
        state.pendingAudition.reasonCode = code;
        const auto guidance = reference_ui::guide (state);
        require (state.checkReady && guidance.shown,
                 "a stopped V explains its next action even when C is ready");
        for (const auto language : {i18n::Language::english, i18n::Language::japanese})
        {
            i18n::ScopedLanguage scoped (language);
            for (const auto size : observatory::sizePresets)
            {
                const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
                auto& shell = *shellHeap;
                shell.setSize (size.width, size.height); shell.setDomain (observatory::Domain::reference);
                shell.setExternalAnalysisBodyActive (true);
                reference_ui::Component panel;
                panel.setPresentationContext (presentation::forEditor (size.width, size.height));
                shell.addAndMakeVisible (panel); panel.setBounds (shell.analysisBodyBounds());
                panel.setState (state);
                const auto texts = a_direction::drawnTexts (panel).joinIntoString ("").removeCharacters (" \t\r\n");
                const auto detail = text_style::shownText (guidance.detail).removeCharacters (" \t\r\n");
                const auto compact = !observatory::isFullDensity (presentation::forEditor (size.width, size.height).density);
                const auto heading = text_style::shownText (guidance.heading).removeCharacters (" \t\r\n");
                require (texts.contains (heading) && texts.contains (detail) && (!compact || panel.guideFit().detail),
                         "V's reason and next operation are drawn whole: " + juce::String (code)
                            + " at " + juce::String (size.width) + " / " + juce::String (int (language))
                            + ", detail fit " + juce::String (panel.guideFit().detail ? 1 : 0) + ", drew " + texts);
                if (images != juce::File {})
                {
                    juce::Image image (juce::Image::ARGB, size.width, size.height, true);
                    juce::Graphics g (image); shell.paintEntireComponent (g, true);
                    const auto file = images.getChildFile ((language == i18n::Language::japanese ? "ja-" : "en-")
                        + juce::String (size.width) + "x" + juce::String (size.height) + "-" + juce::String (code) + ".png");
                    auto output = file.createOutputStream();
                    require (output && juce::PNGImageFormat().writeImageToStream (image, *output), "write V's visible stop guidance");
                }
            }
        }
    }
    state.comparisonSlot = 2;
    require (!reference_ui::guide (state).shown, "a stopped V never conceals the ready C page");
    state.comparisonSlot = 3;
    require (!reference_ui::guide (state).shown, "a stopped V never conceals the other reference page");
}

// A press was refused while something plays on: one notice in the footer, never "stopped".
inline void verifyRefusedAside()
{
    {
        // "Press it again" is about the refusal that is over: the next one ends it, whatever its number.
        using Answer = reference_audition::PendingAuditionView;
        const reference_audition::RefusalMark first {1, 1}, second {1, 2};
        for (const auto& next : { first, second })
        {
            Answer answer { 2, Answer::Stage::sourceChanged, reference_audition::sourceReadBlocked, 0, first, true };
            answer.follow (true, first); reference_guide_contract::require (answer.refused(), "it stands with its refusal");
            answer.follow (false, first);
            reference_guide_contract::require (answer.reasonCode == reference_audition::sourceReadInterrupted, "then says to press again");
            answer.follow (true, next); reference_guide_contract::require (answer.slot == 0, "and is gone with the next refusal");
        }
    }
    using reference_guide_contract::require;
    using View = reference_audition::PendingAuditionView;
    const View none;
    require (reference_ui::refusedAsideText (none).isEmpty() && ! reference_ui::newRefusedAside (none, none),
             "nothing is said without an answer");
    for (const int slot : {1, 2, 3})
    {
        const juce::String letter (reference_ui::roleLetter (slot));
        View blocked {slot, View::Stage::sourceChanged, reference_audition::sourceReadBlocked, 0,
                      reference_audition::RefusalMark {1, 1}, true};
        auto readable = blocked; readable.reasonCode = reference_audition::sourceReadInterrupted;
        const auto allow = reference_ui::refusedAsideText (blocked), again = reference_ui::refusedAsideText (readable);
        require (allow == letter + " cannot start: allow the DAW in System Settings."
                     && again == "Press " + letter + " to start it.", "the notice names the button and the way on");
        for (const auto& english : {allow, again})
        {
            const auto translated = i18n::translate (english, i18n::Language::japanese);
            require (translated != english && translated.startsWith (letter)
                         && ! translated.containsIgnoreCase ("start"), "the notice is Japanese on the Japanese screen");
        }
        require (reference_ui::newRefusedAside (none, blocked) && ! reference_ui::newRefusedAside (blocked, blocked)
                     && reference_ui::newRefusedAside (blocked, readable), "one answer is told once; a new reason is told");
        auto blind = blocked; blind.blind = true;
        require (reference_ui::refusedAsideText (blind).startsWith ("BLIND ") && reference_ui::newRefusedAside (blocked, blind),
                 "a refused BLIND names BLIND, not V");
        auto later = blocked; later.answered = reference_audition::RefusalMark {1, 2};
        require (reference_ui::newRefusedAside (blocked, later), "another refusal of the same role is told");
        // A refused press takes nothing away: the waits it had put aside are kept. A press that waits, or BLIND, is no such press.
        View waits {slot, View::Stage::checking, {}};
        require (reference_ui::pressRefused (blocked, none, slot) && reference_ui::pressRefused (none, blocked, slot)
                     && ! reference_ui::pressRefused (none, none, slot) && ! reference_ui::pressRefused (none, waits, slot)
                     && ! reference_ui::pressRefused (blind, none, slot) && ! reference_ui::pressRefused (blocked, none, slot % 3 + 1),
                 "only the pressed role's own refusal keeps the other waits");
        // The footer repeats an answer only while that answer stands, on the status line as well as beside what sounds.
        using reference_ui::refusalAnswerStands;
        require (refusalAnswerStands (blocked, false, blocked, none) && ! refusalAnswerStands (blocked, false, none, blocked),
                 "beside what sounds: until that answer is over");
        require (refusalAnswerStands (blocked, true, none, blocked) && ! refusalAnswerStands (blocked, true, none, none)
                     && ! refusalAnswerStands (blocked, true, none, readable) && ! refusalAnswerStands (blocked, true, none, waits)
                     && ! refusalAnswerStands (blocked, true, none, blind) && ! refusalAnswerStands (blocked, true, none, later),
                 "on the status line: until it ends, or says something else");
    }
    {
        // C waits for the end of A/B and is pressed again, refused: it does not start when the file is allowed again.
        using live_compare_ui::AfterTail;
        live_compare_ui::AfterTailWait wait;
        wait.action = AfterTail::referenceC; wait.ticket = 7;
        wait.answered (AfterTail::referenceB);
        require (wait.action == AfterTail::referenceC && wait.ticket == 7, "another button's refusal leaves C waiting");
        wait.answered (AfterTail::referenceC);
        require (wait.action == AfterTail::none && wait.ticket == 0, "its own refusal ends the earlier press");
    }
    // The "V: %1" pattern takes a lettered notice first: its two sentences must read in Japanese on their own.
    for (const auto* english : {"V: macOS blocked the file for a moment. Press V again.",
                                "B: the song changed while the press waited. Press B again."})
    {
        const auto translated = i18n::translate (english, i18n::Language::japanese);
        require (! translated.containsIgnoreCase ("press") && ! translated.containsIgnoreCase ("the "),
                 "a lettered notice keeps no English sentence: " + translated);
    }
    // The READY mark goes only from the song the refused snapshot publishes.
    struct Role { juce::String presetId {"set"}, checkId {"check"}, candidateId {"x"}; bool sourceRefused = true, lookRefused = false; };
    Role role;
    require (reference_ui::publishedSongRefused (&role, "set/check/x") && ! reference_ui::publishedSongRefused (&role, "set/check/y"),
             "a song just chosen keeps its READY while the refused one is still published");
    role.sourceRefused = false;
    require (! reference_ui::publishedSongRefused (&role, "set/check/x"), "an allowed song keeps its READY");
}

inline void verifyVersionStopText()
{
    using reference_guide_contract::require;
    using Stage = reference_audition::PendingAuditionView::Stage;
    reference_ui::State state;
    state.separateComparisons = true; state.comparisonSlot = 1;
    state.pendingAudition = {1, Stage::sourceChanged};
    const auto textFor = [&] (const char* code)
    {
        state.versionRejectionCode = code;
        return reference_ui::pendingAuditionText (state);
    };
    const auto changed = textFor ("reference_source_changed");
    require (changed.contains ("FILE") && changed.contains ("CHANGED") && changed.contains ("KIRIN OS"),
             "a verified file revision names the file and its preparation action");
    const auto position = textFor ("reference_alignment_content_changed");
    require (position != changed && position.contains ("POSITION") && position.contains ("PLAY A") && position.contains ("PRESS V"),
             "unconfirmed correspondence tells the user to play A and retry V, without claiming a changed file");
    state.pendingAudition.reasonCode = "reference_alignment_content_changed";
    state.versionRejectionCode.clear();
    require (reference_ui::pendingAuditionText (state) == position,
             "a later ready snapshot cannot erase the reason captured when V stopped");
    state.pendingAudition.reasonCode.clear();
    const auto removed = textFor ("reference_selection_unavailable");
    require (removed.contains ("VERSION") && removed.contains ("CHOOSE") && removed != changed,
             "a removed selection asks for an available version");
    const auto missing = textFor ("reference_source_unavailable");
    require (missing.contains ("SOURCE COULD NOT BE OPENED")
             && missing.contains ("CHECK THE LOCATION IN KIRIN OS") && missing != changed,
             "an unavailable source asks the user to check its location without claiming a revision");
    for (const auto stage : {Stage::sourceChanged, Stage::safetyChanged, Stage::startFailed,
                            Stage::sourceLevelUnavailable})
        for (const auto* code : {"", "reference_alignment_no_match", "reference_source_changed",
            "reference_selection_unavailable", "reference_source_unavailable", "reference_library_rejected",
            "reference_source_contract_rejected", "reference_source_receipt_rejected", "channel_layout_unsupported",
            "reference_selection_changed", "reference_manifest_rejected", "reference_source_open_failed", "reference_alignment_source_unavailable"})
        {
            state.pendingAudition.stage = stage; state.versionRejectionCode = code;
            const auto text = reference_ui::pendingAuditionText (state);
            require (text.contains (" / ") && !text.endsWith ("SELECT AGAIN"), "every V stop carries a specific next action");
            if (juce::String (code) != "reference_source_changed")
                require (!text.contains ("FILE CHANGED"), "an interruption never invents a file revision");
            const auto translated = i18n::translate (text, i18n::Language::japanese);
            for (const auto& word : screen_text_japanese::englishWords (translated))
                require (screen_text_japanese::keptWords().count (word) != 0,
                         "the complete stop reason and next action have Japanese translations: " + translated);
            const auto guidance = reference_ui::guide (state);
            require (guidance.detail == text.fromFirstOccurrenceOf (" / ", false, false),
                     "the guide and status row give the same reason and next step");
        }
    // A refused BLIND is answered in its own name, in the row and in the guide: V would play with its name shown.
    for (const auto* code : {reference_audition::sourceReadBlocked, reference_audition::sourceReadInterrupted})
    {
        state.pendingAudition = {1, Stage::sourceChanged, code};
        const auto version = reference_ui::pendingAuditionText (state);
        state.pendingAudition.blind = true;
        const auto text = reference_ui::pendingAuditionText (state);
        const auto guidance = reference_ui::guide (state);
        const auto translated = i18n::translate (text, i18n::Language::japanese);
        require (version.startsWith ("V STOPPED / ") && text.startsWith ("BLIND STOPPED / ") && ! text.contains ("PRESS V")
                     && guidance.heading == "BLIND STOPPED" && guidance.detail == text.fromFirstOccurrenceOf (" / ", false, false),
                 "a refused BLIND never asks for V: " + text);
        require (translated.startsWith ("BLIND") && ! translated.containsIgnoreCase ("stop") && ! translated.containsIgnoreCase ("press"),
                 "and reads in Japanese: " + translated);
        state.pendingAudition = {1, Stage::sourceChanged};
    }
    verifyVersionStopPage();
    verifyRefusedAside();
    for (const auto stage : {Stage::play, Stage::checking, Stage::level})
    {
        state.pendingAudition.stage = stage;
        const auto text = reference_ui::pendingAuditionText (state);
        require (text.contains ("WAIT") && !text.contains ("STOPPED"), "automatic preparation still reads as a wait");
    }
}
}
