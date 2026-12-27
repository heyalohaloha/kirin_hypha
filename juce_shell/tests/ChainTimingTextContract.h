#pragma once
#include <memory>
#include "../src/AtomicFile.h"
#include "TestTemporaryDirectory.h"
#include "../src/HyphaChainTimingPreference.h"
#include "../src/HyphaChainTimingText.h"
#include "../src/HyphaHoverHelpPreference.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "FooterNoticeContractChecks.h"
#include "TestPathBudget.h"
#include <cstdlib>
#include <iostream>

// The chain timing lines of POST's information menu: a measurement says what it is, a reading
// that was not measured gives its reason and no number, and both read in Japanese (INV-S40).
// The optional footer readout: off by default, shared by every POST, drawn only where it fits.
namespace hypha::tests
{
inline void verifyChainTimingFooterContract()
{
    const auto require = [] (bool value, const char* message)
    {
        if (! value) { std::cerr << "Chain timing footer: " << message << '\n'; std::exit (1); }
    };
    using live_compare::ChainTimingView;
    ChainTimingView measured;
    measured.state = ChainTimingView::State::measuring;
    measured.typicalMs = 0.8312; measured.peakMs = 14.93;
    measured.typicalLoad = 0.312; measured.peakLoad = 5.573;
    auto readout = chain_timing::footerReadout (measured);
    require (readout.text == "CHAIN LOAD 31% / 557%" && readout.caution,
             "a load (share of the block), never milliseconds that read as a PRE/POST offset; "
             "marked when a block took longer than its own length");
    require (! readout.text.contains ("ms"), "the footer leaves milliseconds to the information menu");
    measured.typicalLoad = 0.0004; measured.peakLoad = 0.99;
    readout = chain_timing::footerReadout (measured);
    require (readout.text == "CHAIN LOAD <1% / 99%" && ! readout.caution,
             "a tiny share is not shown as zero; a peak within the block is not marked");
    readout = chain_timing::footerReadout ({});
    require (readout.text == "CHAIN LOAD --" && ! readout.caution, "nothing measured is dashes, not a zero");
    ChainTimingView unavailable;
    unavailable.state = ChainTimingView::State::unavailable;
    require (chain_timing::footerReadout (unavailable).text == "CHAIN LOAD --", "a refused reading is dashes too");
    require (i18n::translate ("CHAIN LOAD 31% / 557%", i18n::Language::japanese) == "CHAIN LOAD 31% / 557%",
             "the readout is a label and values, the same in Japanese");

    const auto directory = hypha::tests::temporaryParent()
        .getNonexistentChildFile ("chain", {}, false);
    require (directory.createDirectory().wasOk(), "temporary preference directory");
    const auto file = directory.getChildFile ("ui-preferences.txt");
    {
        ChainTimingFooterPreference first (file);
        require (! first.isEnabled(), "off until the user turns it on");
        HoverHelpPreference hoverHelp (file);
        require (hoverHelp.setEnabled (false), "hover help shares the file");
        require (first.setEnabled (true), "turning it on is saved");
        ChainTimingFooterPreference otherPost (file);
        require (otherPost.isEnabled(), "every POST reads the same choice");
        HoverHelpPreference hoverHelpAgain (file);
        require (! hoverHelpAgain.isEnabled(), "and it does not overwrite hover help");
        require (otherPost.setEnabled (false), "turning it off is saved");
        first.refreshNowForTest();
        require (! first.isEnabled(), "the other POST follows within its refresh");
        const auto blocker = directory.getChildFile ("not-a-directory");
        require (hypha::storage::writeText (blocker, "blocker"), "blocking file");
        ChainTimingFooterPreference unsaved (blocker.getChildFile ("ui-preferences.txt"));
        require (! unsaved.setEnabled (true) && unsaved.isEnabled(),
                 "a choice that cannot be saved still holds for the session");
    }
    hypha::tests::removeFixtureDirectory (directory);

    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    for (const auto guide : { false, true })
    for (const auto preset : observatory::sizePresets)
    {
        const i18n::ScopedLanguage scoped (language);
        const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
        auto& view = *viewHeap; view.setVisible (true);
        view.setSize (preset.width, preset.height);
        if (guide) view.setGuide ("MASKING 03:18", "3150-3700 HZ", true);
        const auto requireLayout = [&] (bool value, const char* message)
        {
            if (! value)
                std::cerr << "Chain timing footer case: " << preset.width << 'x' << preset.height
                          << ", guide " << guide << ", language "
                          << (language == i18n::Language::japanese ? "ja" : "en") << '\n';
            require (value, message);
        };
        juce::Image image (juce::Image::ARGB, preset.width, preset.height, true);
        {
            juce::Graphics graphics (image);
            view.paintEntireComponent (graphics, true);
        }
        requireLayout (! view.chainReadoutShownForTest(), "nothing is drawn while it is off");
        const juce::String chain ("CHAIN LOAD 31% / 557%");
        const auto compact = chain.replace (" / ", "/");
        const auto shortest = compact.fromFirstOccurrenceOf ("CHAIN ", false, false);
        view.setChainReadout (chain, true);
        {
            juce::Graphics graphics (image);
            view.paintEntireComponent (graphics, true);
        }
        const bool folded = observatory::footerFolds (preset.density);
        // Opt-in look at the rail for review; the checks below do not depend on it.
        if (const auto preview = juce::SystemStats::getEnvironmentVariable (
                "KIRIN_HYPHA_CHAIN_FOOTER_PREVIEW_DIR", {}); preview.isNotEmpty())
            if (auto output = juce::File (preview).getChildFile ("chain-footer-" + juce::String (preset.width)
                + (language == i18n::Language::japanese ? "-ja" : "-en")
                + (guide ? "-guide" : "-plain") + ".png").createOutputStream())
            {
                output->setPosition (0);
                output->truncate();
                juce::PNGImageFormat().writeImageToStream (image, *output);
            }
        // On the folded sizes the readout stays for the whole session, so no meter may lie under it.
        for (const auto domain : { observatory::Domain::time, observatory::Domain::frequency,
                                   observatory::Domain::space, observatory::Domain::level })
        {
            view.setDomain (domain);
            view.setChainReadout ({}, false);
            const auto whole = view.bodyBounds();
            view.setChainReadout (chain, true);
            const auto body = view.bodyBounds();
            const auto strip = view.statusStripBounds();
            requireLayout (folded ? ! strip.isEmpty() && strip.getY() >= body.getBottom()
                                        && strip.getBottom() == whole.getBottom() && body.getTopLeft() == whole.getTopLeft()
                                  : body == whole,
                           "the kept chain timing has its own row below the meter");
        }
        const auto font = monoFont (view.presentationContext(), typography::TextRole::action);
        const auto noNoticeFits = ! folded && text_style::shownWidth (font, shortest)
            <= view.sessionBounds().reduced (6, 0).getWidth();
        requireLayout (view.chainReadoutShownForTest() == noNoticeFits,
                       "a chosen measurement is drawn only when the footer has room");
        // A notice stays in the footer at 150% and above. The optional chain keeps its
        // saved value and paints beside it only when the complete shortest form fits.
        for (const auto* status : { "Now recording", "PRE changed: check PAIR, then MENU > LISTEN to compare again; POST plays "
                                               "meanwhile, and the PRE you chose waits until PAIR shows it again." })
        {
            view.setFeedback (status);
            text_style::ShownTextLog shown;
            {
                juce::Graphics graphics (image);
                view.paintEntireComponent (graphics, true);
            }
            const auto retained = footer_notice::retainedInFooter (view, status);
            requireLayout (retained,
                           "the complete status retains its footer action and tooltip");
            requireLayout (view.chainReadoutForTest() == chain,
                           "a status never changes the chosen chain readout");
            const auto& notice = view.feedbackDetailsAnchor();
            const auto room = view.sessionBounds().reduced (6, 0).withLeft (notice.getRight() + 6);
            const auto fits = ! folded && text_style::shownWidth (font, shortest) <= room.getWidth();
            requireLayout (view.chainReadoutShownForTest() == fits,
                           "the chain is shown beside a status exactly when it fits");
            if (fits)
                requireLayout (shown.texts().contains (chain) || shown.texts().contains (compact)
                               || shown.texts().contains (shortest),
                               "a shown readout paints a complete, bounded form");
            if (! folded)
                requireLayout (! notice.getBounds().intersects (view.guideBounds())
                               && ! room.intersects (notice.getBounds()),
                               "the notice and readout never overlap each other or the guide");
        }
        view.setFeedback ({});
        {
            juce::Graphics graphics (image);
            view.paintEntireComponent (graphics, true);
        }
        requireLayout (view.chainReadoutForTest() == chain
                       && view.chainReadoutShownForTest() == noNoticeFits,
                       "clearing a status restores the chosen readout where it fits");
    }
}

inline void verifyChainTimingTextContract()
{
    const auto require = [] (bool value, const char* message)
    {
        if (! value) { std::cerr << "Chain timing text: " << message << '\n'; std::exit (1); }
    };
    const auto japanese = [] (const juce::String& english)
    { return i18n::translate (english, i18n::Language::japanese); };
    const auto utf8 = [] (const char* text) { return juce::String::fromUTF8 (text); };
    using live_compare::ChainTimingReason;
    using live_compare::ChainTimingView;

    ChainTimingView measured;
    measured.state = ChainTimingView::State::measuring;
    measured.typicalMs = 0.4189; measured.peakMs = 12.34; measured.blockMs = 10.6667;
    measured.typicalLoad = 0.03927; measured.peakLoad = 1.157;
    measured.countedShare = 1.0;
    auto lines = chain_timing::lines (measured);
    require (lines.size() == 2, "a complete measurement is two lines");
    require (lines[0] == "Elapsed 0.42 ms typical / 12.3 ms peak", "times keep about three places");
    require (lines[1] == "Share of a 10.7 ms block: 3.93% typical / 115.7% peak",
             "the share names the block it is a share of, and is not capped at 100%");
    require (japanese (lines[0]) == utf8 (u8"経過時間  通常 0.42 ms ／ Peak 12.3 ms"), "Japanese time line");
    require (japanese (lines[1]) == utf8 (u8"ブロック長（10.7 ms）に対する割合  通常 3.93% ／ Peak 115.7%"),
             "Japanese share line");

    measured.typicalMs = 0.0042; measured.peakMs = 0.0105;
    require (chain_timing::lines (measured)[0] == "Elapsed 0.004 ms typical / 0.011 ms peak",
             "a chain of a few microseconds does not read as zero");

    measured.countedShare = 0.62;
    measured.reason = ChainTimingReason::unevenBlocks;
    lines = chain_timing::lines (measured);
    require (lines.size() == 3
                 && lines[2] == "Counted 62.0% of blocks (PRE and POST get different block lengths)",
             "a partly counted measurement says so and why");
    require (japanese (lines[2]) == utf8 (u8"測定できたブロック 62.0%（PREとPOSTのブロック長が違います）"),
             "the reason inside the line is translated too");

    ChainTimingView unavailable;
    unavailable.state = ChainTimingView::State::unavailable;
    for (const auto reason : { ChainTimingReason::noPre, ChainTimingReason::notPlaying,
                               ChainTimingReason::preFeeding, ChainTimingReason::otherThread,
                               ChainTimingReason::unevenCalls, ChainTimingReason::unevenBlocks,
                               ChainTimingReason::orderUnproven })
    {
        unavailable.reason = reason;
        lines = chain_timing::lines (unavailable);
        require (lines.size() == 1 && lines[0].startsWith ("Not measured: ")
                     && lines[0].length() > 20 && ! lines[0].containsAnyOf ("0123456789"),
                 "no number stands in for a reading that was not measured");
        require (japanese (lines[0]).startsWith (utf8 (u8"測定できません："))
                     && ! japanese (lines[0]).containsAnyOf ("abcdefghijklmnopqrstuvwxyz"),
                 "every reason has Japanese");
    }
    unavailable.reason = ChainTimingReason::notPlaying;
    require (japanese (chain_timing::lines (unavailable)[0]) == utf8 (u8"測定できません：再生が止まっています"),
             "the reason is translated inside its sentence");

    lines = chain_timing::lines ({});
    require (lines.size() == 1 && lines[0] == "Waiting for audio callbacks"
                 && japanese (lines[0]) == utf8 (u8"音声の処理が始まるのを待っています"),
             "before any callback there is nothing to show");
    require (japanese ("PRE to POST chain") == utf8 (u8"PREからPOSTまでのチェーン")
                 && japanese ("Elapsed time between PRE and POST, not CPU usage")
                     == utf8 (u8"PREとPOSTの間の経過時間です。CPU使用率ではありません"),
             "the heading and the note that it is not CPU usage");
}
}
