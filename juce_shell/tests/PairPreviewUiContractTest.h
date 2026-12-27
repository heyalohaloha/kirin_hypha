#pragma once
#include "../src/HyphaWidgets.h"
#include "../src/HyphaPairLabels.h"
#include "../src/HyphaPairBadgeName.h"
#include "../src/HyphaPairLocations.h"
#include "../src/HyphaTextStyle.h"
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <vector>

namespace hypha::tests
{
static_assert (pair_labels::isPairMenuChange (11, 0)); // Unpair does not depend on candidate count.
static_assert (pair_labels::isPairMenuChange (100, 1));
static_assert (pair_labels::isPairMenuChange (102, 3));
static_assert (! pair_labels::isPairMenuChange (0, 3)); // dismiss
static_assert (! pair_labels::isPairMenuChange (103, 3));
static_assert (! pair_labels::isPairMenuChange (2000, 3)); // view-only details
// The connected PRE's badge names no identifier, and two PREs that would read the same are numbered.
template <class Require>
void verifyPairBadgeNames (const Require& require)
{
    struct Row { juce::String instanceId, name; bool hasName; juce::String hostName; int chainPosition = -1; };
    i18n::ScopedLanguage language (i18n::Language::english);
    const Row rows[] { { "1976dd94", "", false, "Vocal" }, { "8a02c1e7", "", false, "Vocal" },
                                  { "33aa0000", "Kick", true, "Drums" }, { "44bb0000", "", false, "" },
                                  { "55cc0000", "", false, "" }, { "66dd0000", "", false, "Bass" },
                       { "77ee0000", "", false, "Keys", 0 }, { "88ff0000", "", false, "Keys", 1 } };
    const auto badge = [&rows] (const char* id, const char* given) { return pair_labels::badgeName (rows, id, given); };
    require (badge ("1976dd94", "") == "Vocal (#1)" && badge ("8a02c1e7", "") == "Vocal (#2)", "same track name is numbered like the list");
    require (badge ("33aa0000", "") == "Kick" && badge ("33aa0000", "Snare") == "Snare", "the PRE's own name comes first");
    require (badge ("66dd0000", "") == "Bass", "a single track name stands alone");
    require (badge ("44bb0000", "") == "Unnamed candidate (#1)" && badge ("55cc0000", "") == "Unnamed candidate (#2)", "unnamed PREs read as the list reads them");
    require (badge ("77ee0000", "") == "Keys / FX 1" && badge ("88ff0000", "") == "Keys / FX 2", "where the list tells rows apart by position, so does the badge");
    require (badge ("99999999", "") == "PRE connected", "an unlisted PRE shows no identifier");
    const Row unnamed[] { { "single", "", false, "" } };
    require (pair_labels::badgeName (unnamed, "single", "") == "PRE", "one anonymous connected PRE is simply PRE");
    require (pair_labels::pairedLabel ("PRE") == "PRE", "the badge must not repeat PRE");
    const Row positioned[] { { "single", "", false, "", 2 } };
    require (pair_labels::badgeName (positioned, "single", "") == "FX 3", "known insert position remains visible");
    for (auto locale : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (locale);
        std::vector<Row> choices { { "a", "", false, "Vocal" }, { "b", "", false, "" },
                                   { "c", "", false, "Bass" }, { "d", "", false, "Keys" },
                                   { "e", "", false, "" }, { "f", "", false, "" } };
        pair_labels::describeLocations (choices, { { "b", "", 2 }, { "a", "  ", 1 },
            { "c", "Bus", 0 }, { "d", "Wrong", 3 }, { "d", "Wrong", 4 } });
        const auto label = [&] (const char* id) { return pair_labels::badgeName (choices, id, {}); };
        require (label ("a") == "Vocal" && label ("b") == "FX 3" && label ("c") == "Bus"
                 && label ("d") == "Keys", "host positions preserve named tracks and reject ambiguous overrides");
        const pair_labels::MenuLabelIndex menu (choices);
        require (menu.label (choices[1]) == "Vocal / FX 2" && choices[3].chainPosition < 0,
                 "a missing FX name keeps the track and its verified location");
        require (menu.label (choices[4]).contains ("(#1)") && menu.label (choices[5]).contains ("(#2)"),
                 "unidentified rows retain their own menu numbers");
    }

    // A PRE taken off the track: the first empty look may only be early, the second says it is gone.
    // A list that was not read to its end says nothing, and a PRE that comes back is named again.
    pair_labels::BadgeNameCache<std::vector<Row>> cache;
    std::vector<Row> now;
    bool whole = true;
    double clock = 0.0;
    const auto look = [&] {
        juce::String shown;
        for (int pass = 0; pass < 2; ++pass) // start the look, then take its answer
        {
            shown = cache.get ("66dd0000", "", clock, [&] { return std::pair { now, whole }; }, [] (auto&) {});
            cache.settle();
        }
        clock += 11.0;
        return shown;
    };
    require (look() == "PRE connected", "one look without the PRE is not yet an answer");
    whole = false;
    require (look() == "PRE connected", "a list that was not read to its end proves nothing");
    whole = true;
    require (look() == "PRE not found", "a removed PRE is not called connected");
    {
        // The badge writes "PRE" once: the words after it must fit beside it.
        const i18n::ScopedLanguage japanese (i18n::Language::japanese);
        require (i18n::tr ("PRE not found").startsWith ("PRE ") && i18n::tr ("PRE connected").startsWith ("PRE "),
                 "the badge would write PRE twice");
    }
    now.push_back ({ "66dd0000", "", false, "Bass" });
    require (look() == "Bass", "a PRE that is back is named again");
    for (auto locale : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (locale);
        now = { { "other", "", false, "" }, { "66dd0000", "", false, "" } };
        require (look() == "PRE", "an anonymous connection never puts the menu description on the badge");
        const auto detail = i18n::tr ("Unnamed candidate (#%1)").replace ("%1", "2");
        require (cache.numberedDetail() == detail, "the connection retains its exact menu number");
        EditableName badge;
        badge.onSelect = [] {};
        badge.setDisplayName ("PRE", cache.numberedDetail());
        require (badge.getTooltip().contains (detail), "the connected PRE can be identified in the tooltip");
        // A literal host track name can coincide with the menu's anonymous label.
        now.insert (now.begin(), Row { "named", "", false, "Unnamed candidate" });
        const pair_labels::MenuLabelIndex numbered (now);
        require (numbered.label (now.back()).contains ("(#3)") && look() == "PRE"
                 && cache.numberedDetail() == i18n::tr ("Unnamed candidate (#%1)").replace ("%1", "3"),
                 "the tooltip follows the menu even when a real track shares its placeholder");
        require (pair_labels::badgeName (now, "named", {}) == "Unnamed candidate",
                 "the named track keeps its own words");
        now.back().chainPosition = 2;
        require (look() == "FX 3" && cache.numberedDetail().isEmpty(), "a known slot replaces the anonymous number");
        badge.setDisplayName ("FX 3", cache.numberedDetail());
        require (! badge.getTooltip().contains (detail), "the old menu number disappears from the tooltip");
        now.back().hostName = "Unnamed candidate (#2)";
        require (look() == now.back().hostName, "a real name is never classified by its spelling");
        cache.forget();
        require (cache.numberedDetail().isEmpty(), "unpair forgets the detail");
    }
}

inline void verifyPairPreviewUiContract()
{
    const auto require = [] (bool ok, const char* message)
    { if (! ok) { std::cerr << "Pair preview UI: " << message << '\n'; std::exit (EXIT_FAILURE); } };
    verifyPairBadgeNames (require);
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        for (int percent : { 100, 150, 200, 300 })
        {
            EditableName badge;
            badge.setPresentationContext (presentation::forEditor (3 * percent, 2 * percent));
            badge.setSize (180 * percent / 100, 24 * percent / 100);
            badge.setFallback (pair_labels::unpaired);
            badge.onSelect = [] {};
            juce::Image image (juce::Image::ARGB, badge.getWidth(), badge.getHeight(), true);
            juce::Graphics graphics (image);
            for (int state : { 0, 1 })
            {
                image.clear (image.getBounds()); // each state is judged on its own pixels
                badge.setModelName ({});
                require (state == 0 || badge.setSelectionPreview (pair_labels::candidateLabel ("Mix", "01234567"), 1), "candidate fits inside border");
                text_style::ShownTextLog shown; badge.paint (graphics);
                require (! shown.areas().empty(), "badge text has an area");
                const auto area = shown.areas().back();
                require (area.getX() >= 2 && area.getRight() <= badge.getWidth() - 2,
                         "unpaired text stays inside both border edges");
                bool neutralText = false;
                for (int y = 3; y < badge.getHeight() - 3 && ! neutralText; ++y)
                    for (int x = 5; x < badge.getWidth() - 5; ++x)
                    {
                        // Solid text stays neutral on every platform; the copper border remains distinct.
                        const auto pixel = image.getPixelAt (x, y);
                        if (pixel.getAlpha() > 180 && pixel.getBrightness() > 0.65f && pixel.getSaturation() < 0.12f)
                        { neutralText = true; break; }
                    }
                require (neutralText, "unpaired text stays neutral instead of orange");
                const auto edge = image.getPixelAt (0, badge.getHeight() / 2);
                require (std::abs (int (edge.getRed()) - int (COL_COPPER.getRed())) < 8
                         && std::abs (int (edge.getGreen()) - int (COL_COPPER.getGreen())) < 8
                         && std::abs (int (edge.getBlue()) - int (COL_COPPER.getBlue())) < 8,
                         "unpaired border uses copper");
            }
        }
    }
    {
        require (pair_labels::candidateLabel ("Mix", "0123456789") == "+ Mix", "candidate uses the product label");
        require (pair_labels::candidateLabel ({}, "0123456789") == "+ PRE", "unnamed candidate is offered as PRE; the identity stays in the tooltip");
        require (pair_labels::candidateLabel (" \t ", "0123456789") == "+ PRE"
                 && pair_labels::candidateLabel (" Mix ", "0123456789") == "+ Mix",
                 "whitespace-only names are unnamed on the badge; ordinary names stay readable");
        require (pair_labels::candidateTooltip (" \t ", "0123456789").startsWith ("PRE / ID 0123456789\n")
                 && pair_labels::shortTooltip (" \t ", "0123456789").startsWith ("PRE / ID 0123456789\n"),
                 "the authoritative ID remains available and a blank-name separator is not emitted");
        const auto tip = pair_labels::candidateTooltip ("Mix", "01234567");
        require (tip == juce::String::fromUTF8 (u8"Mix / 01234567\nClick to connect\n▼ All PREs"), "candidate tooltip actions");
        require (i18n::translate (tip, i18n::Language::japanese).contains (juce::String::fromUTF8 (u8"押して接続"))
                 && i18n::translate (tip, i18n::Language::japanese).contains (juce::String::fromUTF8 (u8"▼ 候補一覧")),
                 "candidate tooltip actions are translated");
    }
    {
        require (i18n::translate (juce::String (pair_labels::menuPrefix) + "Mix", i18n::Language::japanese) == juce::String::fromUTF8 (u8"PRE：Mix"),
                 "candidate menu text is translated from its product form");
        EditableName paired; paired.setSize (90, 24); paired.onSelect = [] {};
        paired.setEnabledTooltip (pair_labels::choose); paired.setModelName ("Long Mix Name");
        require (paired.getTooltip().contains ("PRE  Long Mix Name"), "paired tooltip retains the full name");
        paired.setEnabledTooltip (pair_labels::choose);
        require (paired.getTooltip().contains ("PRE  Long Mix Name"), "tooltip update retains the full name");
        paired.setEditingEnabled (false);
        require (paired.getTooltip().contains ("PRE  Long Mix Name"), "locked paired tooltip retains the full name");
    }
    {
        EditableName badge;
        badge.setSize (180, 24);
        badge.setFallback (pair_labels::unpaired);
        badge.setEnabledTooltip (pair_labels::choose);
        badge.onSelect = [] {};
        juce::Image pixels (juce::Image::ARGB, 180, 24, true);
        juce::Graphics graphics (pixels);
        text_style::ShownTextLog shown;
        {
            i18n::ScopedLanguage language (i18n::Language::english);
            badge.setModelName ({});
            badge.paint (graphics);
            // B-12922: 選べて入る幅なら次の 1 手を書き、そうでなければ NO PRE。
            require (shown.texts().contains (pair_labels::choose), "unpaired badge with room shows what to do next");
            require (badge.getTooltip() == "Choose PRE", "tooltip stays concise");
            shown.clear(); badge.setModelName ("Studio"); badge.paint (graphics);
            require (shown.texts().contains ("PRE  Studio"), "paired badge shows PRE and its name");
            const auto width = text_style::shownWidth (monoFont ({}, typography::TextRole::selector), "PRE Studio");
            badge.setSize (juce::roundToInt (std::ceil (width)) + 1, 24); shown.clear(); badge.paint (graphics);
            require (shown.texts().contains ("PRE Studio"), "a narrow badge gives its room to the name before cutting it");
            badge.setSize (180, 24);
        }
        shown.clear();
        {
            i18n::ScopedLanguage language (i18n::Language::japanese);
            badge.setModelName ({}); badge.paint (graphics);
            require (shown.texts().contains (i18n::tr (pair_labels::choose)), "Japanese wide unpaired badge");
        }
        badge.setEditingEnabled (false); // 選べない間は、次の 1 手を書かず NO PRE
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        {
            i18n::ScopedLanguage scoped (language);
            shown.clear(); badge.setModelName ({}); badge.paint (graphics);
            require (shown.texts().contains (i18n::tr (pair_labels::unpaired)), "a locked unpaired badge shows NO PRE");
        }
    }
    EditableName name;
    name.setPresentationContext (presentation::forEditor (900,600)); name.setSize (300,30);
    name.setModelName ({}); name.setFallback ("SELECT PRE");
    bool selected = false, demanded = false;
    name.onSelect = [&] { selected = true; }; name.onPreviewDemand = [&] { demanded = true; };
    require (name.setSelectionPreview ("+ PRE 01234567",7), "the full explicit identity label fits");
    require (name.paintedSelectionGeneration() == 0 && !selected, "receiving a result cannot authorize an unseen label or connect");
    juce::Image image (juce::Image::ARGB,300,30,true); juce::Graphics graphics (image); name.paint (graphics);
    require (name.paintedSelectionGeneration() == 7,"painting acknowledges this exact preview generation");
    name.focusGained (juce::Component::focusChangedByTabKey);
    require (demanded && !selected,"keyboard focus requests evidence but never connects");
    require (name.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)) && selected,"keyboard selection has a direct action");
    name.setSelectionPreview ("+ PRE 76543210",8);
    // B-11210: the receipt keeps naming the label actually painted; the editor latches that identity
    // and rechecks it live before connecting. An unseen generation is never acknowledged.
    require (name.paintedSelectionGeneration() == 7,"a changed generation is not acknowledged before it is painted");
    name.paint (graphics);
    require (name.paintedSelectionGeneration() == 8,"painting the changed label acknowledges the new generation");
    name.setSize (70,30);
    name.paint (graphics); require (name.paintedSelectionGeneration() == 0,"resize invalidates a preview before the next timer update");
    require (!name.setSelectionPreview ("+ PRE 76543210",8),"narrow labels retain the ordinary menu instead of truncating identity");
    name.paint (graphics); require (name.paintedSelectionGeneration() == 0,"a clipped preview cannot be selected as displayed");
    // The editor's real badge widths (status slot less LED, menu target and gap): a candidate whose
    // name does not fit still reads as a connectable PRE, never as NO PRE, and is not a receipt.
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        for (const auto [percent, width] : { std::pair { 100, 62 }, { 125, 68 }, { 150, 68 }, { 200, 104 }, { 300, 174 } })
        {
            EditableName badge;
            badge.setPresentationContext (presentation::forEditor (3 * percent, 2 * percent));
            badge.setSize (width, 24 * percent / 100);
            badge.setFallback (pair_labels::unpaired); badge.onSelect = [] {};
            for (const auto* heading : { "PRE", "FX 3", "Mix" })
            {
                badge.setDisplayName (heading);
                juce::Image pixels (juce::Image::ARGB, badge.getWidth(), badge.getHeight(), true);
                juce::Graphics g (pixels);
                text_style::ShownTextLog shown;
                badge.paint (g);
                const auto selector = monoFont (presentation::forEditor (3 * percent, 2 * percent), typography::TextRole::selector);
                const auto paintedWidth = text_style::shownWidth (selector, shown.texts().joinIntoString ({}));
                require (paintedWidth <= width, "the full connected label stays inside the badge");
                require (shown.texts().joinIntoString ({}).removeCharacters (" ") ==
                         pair_labels::pairedLabel (heading).removeCharacters (" "),
                         "the connected badge fits without a repeated prefix or ellipsis");
                const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_PAIR_BADGE_OUTPUT", {});
                if (output.isNotEmpty())
                {
                    const juce::File directory (output);
                    require (directory.createDirectory().wasOk(), "connected badge directory");
                    const auto file = juce::String (language == i18n::Language::japanese ? "jp-" : "en-")
                        + "connected-" + juce::String (heading).removeCharacters (" ") + "-" + juce::String (percent) + ".png";
                    auto out = directory.getChildFile (file).createOutputStream();
                    require (out && out->setPosition (0) && out->truncate().wasOk()
                             && juce::PNGImageFormat().writeImageToStream (pixels, *out), "connected badge PNG");
                }
            }
            badge.setDisplayName ({});
            for (const auto& label : { pair_labels::candidateLabel ({}, "80f7f102aa"),
                                       pair_labels::candidateLabel ("0123456789ABCDEF", "80f7f102aa") })
            {
                const bool full = badge.setSelectionPreview (label, 9);
                require (full || badge.setSelectionPreview (pair_labels::candidateShort, 0), "a candidate always has a label that fits");
                juce::Image pixels (juce::Image::ARGB, badge.getWidth(), badge.getHeight(), true);
                juce::Graphics g (pixels); text_style::ShownTextLog shown; badge.paint (g);
                require (! shown.texts().contains ("NO PRE") && ! shown.texts().contains (juce::String::fromUTF8 (u8"PREなし")),
                         "a connectable PRE is never shown as no PRE");
                require (full == (badge.paintedSelectionGeneration() == 9), "only a full identity is a painted receipt");
            }
        }
    }
    {
        // Whether an identity fits depends on the platform font; the short label must fit either way.
        EditableName badge; badge.setPresentationContext (presentation::forEditor (450, 300)); badge.setSize (68, 36);
        badge.setFallback (pair_labels::unpaired); badge.onSelect = [] {};
        require (badge.setSelectionPreview (pair_labels::candidateShort, 0), "the short candidate label fits at 150%");
    }
}
}
