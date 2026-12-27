#pragma once
#include <memory>

#include "ReferenceTextRepairsTest.h"
#include "../src/HyphaReferenceSongChoice.h"
#include <cstdlib>
#include <iostream>

namespace hypha::tests::reference_b_publication_readout
{
inline bool sameLine (const juce::StringArray& lines, const juce::String& first, const juce::String& second)
{
    for (const auto& line : lines)
        if (line.contains (first) && (second.isEmpty() || line.contains (second))) return true;
    return false;
}

// The fixed ASCII painting delegates to JUCE, bypassing ShownTextLog. Compare only the
// value Label against JUCE's literal painting with the exact same label state and font.
inline bool drawsLiteralPickerValue (juce::ComboBox& picker, const juce::String& expected)
{
    using Base = juce::LookAndFeel_V4;
    for (auto* child : picker.getChildren())
        if (auto* label = dynamic_cast<juce::Label*> (child); label != nullptr && label->isVisible())
        {
            if (label->getText() != expected || label->getLocalBounds().isEmpty()) return false;
            juce::Image actual (juce::Image::ARGB, label->getWidth(), label->getHeight(), true);
            juce::Image literal (juce::Image::ARGB, label->getWidth(), label->getHeight(), true);
            juce::Graphics shown (actual), reference (literal);
            auto& look = static_cast<Base&> (picker.getLookAndFeel());
            look.drawLabel (shown, *label);
            look.Base::drawLabel (reference, *label);
            for (int y = 0; y < literal.getHeight(); ++y)
                for (int x = 0; x < literal.getWidth(); ++x)
                    if (actual.getPixelAt (x, y) != literal.getPixelAt (x, y)) return false;
            return true;
        }
    return false;
}

inline juce::StringArray drawnPickerMenuItem (juce::ComboBox& box, const juce::PopupMenu::Item& item)
{
    juce::Image image (juce::Image::ARGB, 430, 40, true);
    juce::Graphics g (image);
    const text_style::ShownTextLog log;
    box.getLookAndFeel().drawPopupMenuItemWithOptions (
        g, image.getBounds(), false, item, juce::PopupMenu::Options().withTargetComponent (&box));
    return log.texts();
}

inline void verify()
{
    using namespace reference_ui;
    using Language = i18n::Language;
    using Tracking = reference_audition::TrackingState;
    juce::StringArray failures;
    const auto check = [&] (bool ok, const char* label, const juce::String& observed)
    {
        if (! ok) failures.add (juce::String (label) + " / drew: " + observed);
    };
    auto state = reference_text_repairs::bState();
    const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
    auto& shell = *shellHeap;
    shell.setSize (900, 600);
    shell.setDomain (observatory::Domain::reference);
    shell.setExternalAnalysisBodyActive (true);
    Component panel;
    shell.addAndMakeVisible (panel);
    panel.setPresentationContext (presentation::forEditor (900, 600));
    panel.setBounds (shell.analysisBodyBounds());
    panel.setStatusInFooter (true);
    auto& footer = panel.footerStatusStrip();
    const auto show = [&] (const State& next)
    {
        panel.setState (next);
        footer.setBounds (shell.statusStripBounds().withZeroOrigin());
        footer.setVisible (true);
        footer.resized();
    };
    const auto utf = [] (const char* text) { return juce::String::fromUTF8 (text); };

    auto missing = state;
    missing.songs[0].label = "READY"; // raw title; separately carry the already-published missing-source fact
    missing.songFacts[0].sourceMissing = true;
    missing.songFacts[0].prepared = false;
    missing.songs[1].label = "Mix   NOT FOUND"; // the suffix is literally part of this healthy song's name
    missing.songFacts[1].prepared = true;
    markSourceMissing (missing.songFacts[0].preparation);
    for (const auto language : { Language::english, Language::japanese, Language::english })
    {
        const i18n::ScopedLanguage local (language);
        show (missing);
        auto* list = dynamic_cast<SongList*> (panel.findChildWithID ("reference-song-list"));
        auto* picker = dynamic_cast<juce::ComboBox*> (panel.findChildWithID ("reference-song"));
        reference_guide_contract::require (list && list->isVisible() && picker && picker->isVisible()
                                               && ! list->rows().empty() && list->rows()[0].preparation == "NOT FOUND",
                                           "the 300% B list and closed picker show a known missing source");
        const auto listText = a_direction::drawnTexts (*list);
        const auto pickerText = a_direction::drawnTexts (*picker).joinIntoString (" | ");
        const auto lack = language == Language::japanese ? utf (u8"見つかりません") : juce::String ("NOT FOUND");
        check (listText.contains ("READY"), "B list draws the literal song title READY", listText.joinIntoString (" | "));
        check (listText.contains (lack), "B list translates only the missing-source state", listText.joinIntoString (" | "));
        // The log holds what is really painted: a narrow picker may shorten the title, never the state.
        check ((pickerText.contains ("READY") || pickerText.contains (utf (u8"REA…"))) && pickerText.contains (lack)
                   && (language != Language::japanese || ! pickerText.contains ("NOT FOUND")),
               "closed B picker keeps literal title and localises the missing-source state", pickerText);
        check (picker->getSelectedId() == 1 && picker->getItemText (1) == "Mix   NOT FOUND"
                   && list->rows()[1].title == "Mix   NOT FOUND",
               "a healthy song's status-like suffix stays in its title and selection keeps the original ID", picker->getItemText (1));
        juce::Image image (juce::Image::ARGB, 430, 40, true);
        juce::Graphics g (image);
        auto& look = picker->getLookAndFeel();
        const auto options = juce::PopupMenu::Options().withTargetComponent (picker);
        for (int index = 0; index < 2; ++index)
        {
            juce::PopupMenu::Item menuItem (picker->getItemText (index));
            menuItem.itemID = index + 1;
            const text_style::ShownTextLog log;
            look.drawPopupMenuItemWithOptions (g, image.getBounds(), false, menuItem, options);
            const auto expected = index == 0 ? "READY   " + lack : juce::String ("Mix   NOT FOUND");
            check (log.texts().contains (expected), "B song menu draws the exact title and only a separately typed state",
                   log.texts().joinIntoString (" | "));
        }
    }

    {
        const i18n::ScopedLanguage local (Language::japanese);
        const auto realStatus = utf (u8"Kirin OSに音源なし");
        auto literalB = state;
        literalB.songs[0].label = "READY";
        show (literalB);
        auto* b = dynamic_cast<juce::ComboBox*> (panel.findChildWithID ("reference-song"));
        reference_guide_contract::require (b && b->isVisible() && b->getSelectedId() == 1,
                                           "B has the registered READY selected");
        const auto bClosed = a_direction::drawnTexts (*b);
        check (bClosed.contains ("READY"), "closed B picker paints READY literally in Japanese", bClosed.joinIntoString (" | "));
        juce::PopupMenu::Item bItem (b->getItemText (0));
        bItem.itemID = b->getItemId (0);
        const auto bText = drawnPickerMenuItem (*b, bItem);
        check (bText.contains ("READY"), "open B picker paints READY literally in Japanese", bText.joinIntoString (" | "));

        auto cState = a_direction::checkState();
        cState.blindLargeScreen = true;
        cState.checks = { { "chk-low/cand-1", "Low End  /  READY", "Low End", "READY" },
                          { "chk-low/cand-2", "Low End  /  NO SOURCE IN KIRIN OS", "Low End", "NO SOURCE IN KIRIN OS" },
                          { "chk-air/", "Air / NO SOURCE IN KIRIN OS", "Air", "NO SOURCE IN KIRIN OS" },
                          { "chk-legacy/", "Legacy / NO SOURCE IN KIRIN OS" } };
        show (cState);
        auto* c = dynamic_cast<SelectionControl*> (panel.findChildWithID ("reference-check-song"));
        reference_guide_contract::require (c && c->isVisible() && c->getSelectedId() == 1,
                                           "C has the registered READY selected");
        check (drawsLiteralPickerValue (*c, "READY"), "closed C picker paints READY literally in Japanese", c->getText());
        const auto menu = c->makeMenu();
        juce::PopupMenu::MenuItemIterator row (menu);
        for (const auto* expected : { "READY", "NO SOURCE IN KIRIN OS" })
        {
            reference_guide_contract::require (row.next(), "C popup contains both registered title rows");
            const auto actual = drawnPickerMenuItem (*c, row.getItem());
            check (actual.contains (expected), "open C picker paints status-like titles literally", actual.joinIntoString (" | "));
        }
        for (const auto* id : { "chk-air/", "chk-legacy/" })
        {
            cState.checkId = id;
            show (cState);
            const auto stored = a_direction::drawnTexts (*c);
            check (c->getText() == realStatus && stored.contains (realStatus),
                   "closed C picker localises the actual no-source status (current and legacy)", stored.joinIntoString (" | "));
            const auto missingMenu = c->makeMenu();
            juce::PopupMenu::MenuItemIterator missingRow (missingMenu);
            reference_guide_contract::require (missingRow.next(), "C menu model contains the no-source status row");
            const auto actual = drawnPickerMenuItem (*c, missingRow.getItem());
            check (actual.contains (realStatus), "C menu renders the actual no-source status in Japanese", actual.joinIntoString (" | "));
        }
    }

    auto playing = state;
    playing.transportPlaying = playing.bSelected = playing.audibleHeard = playing.referenceWraps = true;
    playing.audibleComparisonSlot = 3;
    playing.audibleSongId = playing.songId;
    playing.tracking = Tracking::following;
    playing.rangeShortfallDb = 4.3;
    playing.peakShortfallDb = 0.0;
    playing.action = {};
    playing.actionText.clear();
    for (const auto language : { Language::english, Language::japanese })
    {
        const i18n::ScopedLanguage local (language);
        const auto japanese = language == Language::japanese;
        const auto amount = japanese ? utf (u8"音量がAより4.3 dB小さい") : juce::String ("4.3 dB UNDER A");
        const auto adjustment = japanese ? utf (u8"調整上限") : juce::String ("LEVEL MATCH LIMIT");
        show (playing);
        const auto ranged = a_direction::drawnTexts (footer);
        check (sameLine (ranged, amount, adjustment), "B range-limited footer keeps the amount and adjustment limit together",
               ranged.joinIntoString (" | "));

        auto peak = playing;
        peak.rangeShortfallDb = 0.0;
        peak.peakShortfallDb = 4.3;
        peak.gainLimited = true;
        peak.appliedGainDb = 1.0;
        peak.action = { ActionKind::lowerAAndPlay, { 3, -4.3, "bound-source", 7, 9 } };
        peak.actionText = "LOWER A 4.3 dB";
        show (peak);
        const auto issue = runtime_view::rejectedStatus ("reference_library_revision_conflict");
        const auto prior = a_direction::drawnTexts (footer);
        const auto localIssue = text_style::shownText (issue);
        const auto shortIssue = japanese ? utf (u8"Bの更新失敗") : juce::String ("B UPDATE FAILED");
        auto* action = findReferenceControl (panel, "reference-action");
        reference_guide_contract::require (action && action->isVisible()
                                               && sameLine (prior, amount, {})
                                               && ! sameLine (prior, localIssue, {}) && ! sameLine (prior, shortIssue, {}),
                                           "before failure B is audibly selected, with the amount and LOWER A visible");
        // Inject only the already mapped read failure; the old accepted audible identity stays in State.
        peak.publicationIssue = issue;
        show (peak);
        const auto rendered = a_direction::drawnTexts (footer);
        const auto layout = panel.statusTextLayout (footer.getLocalBounds());
        check (layout.line.text.contains (issue), "B peak approval retains the rejected new publication in its status", layout.line.text);
        const auto compactTemplate = i18n::tr (utf (u8"B update failed · level %1 dB below A").replace ("%1", "4.3"));
        check (compactTemplate == (japanese ? utf (u8"Bの更新失敗・音量がAより4.3 dB小")
                                            : utf (u8"B update failed · level 4.3 dB below A")),
               "the compact catalogue line preserves the kind, direction and unit of the level difference", compactTemplate);
        const auto visibleAmount = japanese ? amount : juce::String ("LEVEL 4.3 dB UNDER A");
        const auto compactAmount = japanese
            ? sameLine (rendered, utf (u8"音量がAより4.3 dB小"), shortIssue)
                || sameLine (rendered, utf (u8"音量 A−4.3 dB"), shortIssue)
            : sameLine (rendered, "level 4.3 dB below A", "B update failed");
        check ((sameLine (rendered, visibleAmount, localIssue) || sameLine (rendered, visibleAmount, shortIssue)
                    || compactAmount) && action->isVisible(),
               "visible B peak approval identifies the level below A and both notices without removing LOWER A",
               juce::String (layout.textArea.getWidth()) + "px / " + rendered.joinIntoString (" | "));
        if (! sameLine (rendered, amount, localIssue))
        {
            const auto hover = text_style::shownText (panel.statusLineHelp (layout.primary.getCentre()));
            check (layout.cut && hover.contains (localIssue),
                   "when the footer abbreviates the failure, hovering keeps the complete cause and retry instruction", hover);
        }
        // Preserve the original full-text assertion with a synthetic wider status rail.
        // No window geometry or font is changed by the product fix.
        footer.setSize (1200, footer.getHeight());
        footer.resized();
        const auto wide = a_direction::drawnTexts (footer);
        check (sameLine (wide, visibleAmount, localIssue) && action->isVisible(),
               "a full-width B status keeps both complete notices and LOWER A", wide.joinIntoString (" | "));
    }
    if (failures.isEmpty()) return;
    std::cerr << "Reference B publication and readout contract:\n" << failures.joinIntoString ("\n") << '\n';
    std::exit (EXIT_FAILURE);
}
}
