#pragma once
#include "TestProcessorStorage.h"
// 2026-10-04：300% 以上ではどの画面も同じ説明の行を使い、項目が何で、どう使うかまで言う。
// 300% 以上の LEVEL・TIME・FREQ・SPACE で項目を指すと、その説明を足元に
// 出す（PluginEditorHelpLine.cpp・HyphaHelpLineBar.h）。図・値・タブの説明は足元の段の全幅に、足元のボタンの説明は左の
// 状態の所に出し、足りなければ上へ広げて両言語で全部の語を出す（HelpLineWholeTextCheck.h）。200% 以下は吹き出しのまま、REF の B・C・V も同じ行（REF の説明の文の試験は
// ReferenceHoverHelpTest.h）。
#include "EditorProductChecks.h"
#include "ReferenceStatusPlacementCheck.h"
#include "../src/HyphaAnalysisUiText.h"
#include "../src/HyphaAttackBandPainter.h"
#include "../src/HyphaAttackBandSummaryPainter.h"
#include "../src/HyphaHelpLineText.h"
#include "../src/HyphaLevelMetricContract.h"
#include "../src/HyphaLiveCompareRecoveryText.h"

#include <cmath>
#include <set>

namespace hypha::tests::editor_product
{
template <class Tag, typename Tag::Type Member> struct HelpLineAccess
{
    friend typename Tag::Type helpLineMember (Tag) { return Member; }
};

struct HelpLinePage
{
    using Type = void (KirinHyphaEditor::*) (analysis_navigation::Page);
    friend Type helpLineMember (HelpLinePage);
};
template struct HelpLineAccess<HelpLinePage, &KirinHyphaEditor::setAnalysisPage>;

// The helps the line can show, each with whether it has the whole footer row or only the status.
struct HelpLineTexts
{
    std::set<juce::String> row, footer;
    void add (const juce::String& help, bool wholeRow)
    {
        if (help.isNotEmpty()) (wholeRow ? row : footer).insert (help_line::forLine (help, wholeRow));
    }
};

// Points at every 6 px of the editor the way a pointer does (the component under it sees the move
// first, so the help that follows the pointer is current) and gathers what the line would show.
// Returns how many points had a help.
inline int addPointedHelps (KirinHyphaEditor& editor, HelpLineTexts& texts, int step = 6)
{
    editor.createComponentSnapshot (editor.getLocalBounds()); // the value tiles note their help as they paint
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    int pointed = 0;
    for (int y = 0; y < editor.getHeight(); y += step)
        for (int x = 0; x < editor.getWidth(); x += step)
        {
            const juce::Point<int> point { x, y };
            if (auto* under = editor.getComponentAt (point); under != nullptr && under != &editor)
            {
                const auto local = under->getLocalPoint (&editor, point).toFloat();
                under->mouseMove (juce::MouseEvent (source, local, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, under, under,
                                                    now, local, now, 0, false));
            }
            const auto line = editor.helpLineAt (point);
            if (line.text.isEmpty()) continue;
            (line.wholeRow ? texts.row : texts.footer).insert (line.text);
            ++pointed;
        }
    return pointed;
}

// The footer controls that appear only with a paired PRE (PRE / POST Listen, Blind and the live
// comparison's own buttons): hidden in this test, they show the same help when they appear.
inline void addPairedFooterHelps (observatory::View& view, HelpLineTexts& texts)
{
    for (auto* child : view.getChildren())
        if (child->getComponentID().startsWith ("observatory-live") || child->getComponentID() == "observatory-local-blind")
            if (auto* client = dynamic_cast<juce::TooltipClient*> (child)) texts.add (client->getTooltip(), false);
}

// Help that pointing cannot reach in this test: it follows a paired PRE, a measured hit, a live
// comparison or a held value. Written out here so the line is checked for them all the same.
inline void addHelpsBeyondPointing (HelpLineTexts& texts)
{
    // The live comparison's status told whole (pointing at the status): every cause, every next step.
    for (int reason = 0; reason <= static_cast<int> (live_compare::RecoveryReason::loopClockUnavailable); ++reason)
        for (int action = 0; action <= static_cast<int> (live_compare_ui::RecoveryAction::busy); ++action)
            if (const auto* next = live_compare_ui::nextStep (static_cast<live_compare_ui::RecoveryAction> (action)); *next != 0)
                texts.add (juce::String ("LISTEN: ")
                    + live_compare_ui::cause (static_cast<live_compare::RecoveryReason> (reason)) + ". " + next, true);
    using namespace analysis_ui;
    for (std::uint8_t mode = 0; mode < 4; ++mode) texts.add (channelModeTooltip (mode), true);
    for (const auto absolute : { false, true })
        for (const auto stereo : { false, true }) texts.add (midSideModeTooltip (absolute, stereo), true);
    for (const auto& text : { midSideSpectrumPlotTooltip(), spectrumPlotTooltip(), absoluteSpectrumPlotTooltip(), absoluteSpectrumPlotTooltip (false),
                              approximateFrequencyTooltip(), deltaLegendTooltip(), preLegendTooltip(), postLegendTooltip(),
                              markTooltip (true), markTooltip (false), focusTrailTooltip (true), focusTrailTooltip (false),
                              sharpnessDeltaTooltip(), liveOverviewTooltip(), liveMetricTooltip (0), liveMetricTooltip (1),
                              liveMetricTooltip (2) })
        texts.add (text, true);
    for (const auto* text : { "RAW: POST - PRE in dB; weak bands are reduced on screen",
                              "SHAPE: same-window energy is normalized; bands without enough signal are blank",
                              "Return to Spectrum",
                              "Spectrum: frequency level and difference" })
        texts.add (text, true);
    texts.add (psbOverviewTooltip (true), true);
    texts.add (psbOverviewTooltip (false), true);
    for (std::uint8_t band = 0; band <= attack_band::bandCount; ++band)
        texts.add (attack_band_painter::chipTooltip (band), true);
    texts.add (attack_band_painter::predatesTooltip(), true);
    texts.add (attack_band_painter::paneTooltip (true), true);
    texts.add (attack_band_painter::paneTooltip (false), true);
    for (const auto lane : attack_lanes::bandLanes) texts.add (attack_band_painter::laneTooltip (lane), true);
    for (std::size_t lane = 0; lane < attack_ui::laneCount; ++lane)
        for (const auto delta : { false, true }) texts.add (attack_band_summary_painter::laneTooltip (lane, delta), true);
    texts.add (attack_band_summary_painter::cardTooltip(), true);
    using level_metrics::Metric;
    for (const auto metric : { Metric::momentary, Metric::shortTerm, Metric::integrated, Metric::maximumTruePeak,
                               Metric::loudnessRange, Metric::plr, Metric::truePeak, Metric::crest, Metric::psr })
        for (const auto* side : { "POST. ", "PRE. ", "POST minus PRE. " })
            texts.add (juce::String (side) + level_metrics::scopeHelp (metric), true);
    for (const auto* side : { "POST. ", "PRE. " }) texts.add (juce::String (side) + "True Peak above loudness, last 3 s", false);
    for (const auto* text : { "No active signal.", "Measurement stopped. Reload Hypha", "Waiting for the recording pair.", "Ready to record",
                              "Measurement is active.", "Recording is active.", "A saved result is available." })
        texts.add (text, true);
    for (const auto* text : {
             "Compensation off: enable it (POST)",
             "PRE 9999.99 ms late / Check delay compensation",
             "PRE 9999.99 ms early / Check delay compensation",
             "Timing unavailable; check PRE and play (POST)",
             "Listen to PRE, the input of this chain, at the level MATCH set",
             "Listen to PRE, the input of this chain. MATCH levels it to POST",
             "Listen to POST, lowered by the attenuation you approved", "Listen to POST, the output of this chain",
             "AUTO: PRE follows POST loudness within 0.5 dB, up to 6 dB from your MATCH, lower if the TP ceiling needs it. Press to turn MATCH off; MATCH again and AUTO are in MENU",
             "MATCH stopped at the true-peak ceiling: PRE is still quieter than POST. Press to turn MATCH off; MATCH again is in MENU",
             "MATCH is on. Press to turn it off; MATCH again and AUTO are in MENU",
             "MATCH is off: PRE and POST play at their own levels. Press to turn the same MATCH on",
             "MATCH is off: A and B play at their own levels. Press MATCH to turn the same MATCH on",
             "Match PRE to POST loudness over the latest four seconds",
             "Match A to B loudness over the latest four seconds",
             "MATCH is on. Press MATCH to turn it off; MATCH again and AUTO are in MENU",
             "AUTO: A follows B loudness within 0.5 dB, up to 6 dB from your MATCH, lower if the TP ceiling needs it. Press AUTO to turn MATCH off; MATCH again and AUTO are in MENU",
             "MATCH stopped at the true-peak ceiling: A is still quieter than B. Press to turn MATCH off; MATCH again is in MENU",
             "Finish Record before PRE / POST Blind", "Match levels and compare while the song plays" })
        texts.add (text, false);
    texts.add (juce::String (live_compare_ui::unmeasuredNotice()) + " / " + live_compare_ui::chainDelayNotice(), false);
    texts.add (live_compare_ui::notRemeasuredNotice(), false);
}

// The width the line has for its text: the whole footer row, and the status up to the first footer control.
inline std::pair<int, int> helpLineWidths (observatory::View& view)
{
    const auto footer = view.footerBounds();
    int status = footer.getRight();
    for (auto* child : view.getChildren())
        if (child->isVisible() && child != &view.feedbackDetailsAnchor() && dynamic_cast<juce::Button*> (child) != nullptr
            && footer.contains (child->getBounds().getCentre()))
            status = juce::jmin (status, child->getX() - 4);
    return { footer.getWidth() - 16, status - footer.getX() - 16 };
}

// Diagnostic only: the product has window zoom presets, not an independent font zoom.
// Widths beyond 100% at a fixed window are hypothetical probes, never a product pass.
inline void reportOrdinaryTextFitMatrix()
{
    using observatory::Domain;
    using Page = analysis_navigation::Page;
    struct Surface { const char* name; Domain domain; Page page; bool textViaMainHelp; };
    constexpr Surface surfaces[] {
        { "LEVEL", Domain::level, Page::meters, true }, { "TIME", Domain::time, Page::run, true },
        { "FREQ", Domain::frequency, Page::spectrum, true }, { "SPACE", Domain::space, Page::meters, true },
        { "REFERENCE-A-PANEL", Domain::reference, Page::meters, false },
        { "MEASURE", Domain::measure, Page::meters, true },
        { "APP-PICKER", Domain::reference, Page::meters, false },
        { "LISTEN-PAIRED", Domain::level, Page::meters, false },
        { "BLIND-DIALOG", Domain::level, Page::meters, false },
        { "SETTINGS-MENU", Domain::level, Page::meters, false },
        { "STOP-REASON", Domain::measure, Page::meters, false }
    };
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    auto owner = std::make_unique<Processor> (Processor::Role::Post);
    auto& processor = *owner;
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
    std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditorIfNeeded());
    auto* editor = dynamic_cast<KirinHyphaEditor*> (base.get());
    auto* view = editor != nullptr ? component<observatory::View> (*editor) : nullptr;
    require (editor != nullptr && view != nullptr, "matrix uses the normal shipping editor");
    editor->setVisible (true);
    auto clean = [] (juce::String value) { return value.replaceCharacters ("\t\n\r", "   ").toStdString(); };
    std::cout << "surface\twidth\theight\tfont_probe_pct\tlanguage\taperture\tavailable\tneeded\tstatus\ttext\n";
    for (const auto index : { 0, 2, 3, 4 })
    {
        const auto& preset = observatory::sizePresets[static_cast<std::size_t> (index)];
        editor->setSize (preset.width, preset.height);
        for (const auto& surface : surfaces)
        {
            view->onDomainChange (surface.domain);
            if (surface.page != Page::meters)
                (editor->*helpLineMember (HelpLinePage {})) (surface.page);
            for (const auto language : { i18n::Language::english, i18n::Language::japanese })
            {
                const i18n::ScopedLanguage locale (language);
                (editor->*privateMember (SyncLanguage {})) (true);
                HelpLineTexts observed;
                // Below 300% the bubble has a different aperture, and is not measured by this probe.
                if (surface.textViaMainHelp && index == 4)
                    addPointedHelps (*editor, observed);
                const auto [row, status] = helpLineWidths (*view);
                const auto basic = labelFont (view->presentationContext(), typography::TextRole::unit,
                                              typography::Composition::information);
                for (const auto pct : { 100, 200, 300 })
                {
                    const auto prefix = [&] {
                        std::cout << surface.name << '\t' << preset.width << '\t' << preset.height << '\t'
                                  << pct << '\t' << (language == i18n::Language::japanese ? "ja" : "en") << '\t';
                    };
                    if (observed.row.empty() && observed.footer.empty())
                    {
                        prefix();
                        std::cout << "-\t-\t-\t" << (surface.textViaMainHelp && index != 4
                            ? "separate-bubble-unmeasured" : "separate-surface-unmeasured") << "\t-\n";
                        continue;
                    }
                    const auto font = labelFont (basic, basic.getHeight() * static_cast<float> (pct) / 100.0f);
                    for (const auto whole : { true, false })
                        for (const auto& text : whole ? observed.row : observed.footer)
                        {
                            const auto available = whole ? row : status;
                            const auto width = text_style::shownWidth (font, text);
                            require (std::isfinite (width) && width >= 0.0f, "measured width is finite");
                            prefix();
                            std::cout << (whole ? "row" : "footer") << '\t' << available << '\t' << width
                                      << '\t' << (pct != 100 ? "synthetic-font-probe"
                                        : width > static_cast<float> (available) ? "width-over" : "width-fits")
                                      << '\t' << clean (text_style::shownText (text)) << '\n';
                        }
                }
            }
        }
    }
    processor.editorBeingDeleted (editor);
    base.reset();
    processor.releaseResources();
}

// The first picture of a panel can round one level apart from the next ones; a letter is far more.
inline bool sameHelpPixels (const juce::Image& a, const juce::Image& b)
{
    const auto alike = [] (juce::uint8 x, juce::uint8 y) { return std::abs (int (x) - int (y)) <= 2; };
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
        {
            const auto p = a.getPixelAt (x, y), q = b.getPixelAt (x, y);
            if (! alike (p.getRed(), q.getRed()) || ! alike (p.getGreen(), q.getGreen()) || ! alike (p.getBlue(), q.getBlue())) return false;
        }
    return a.getBounds() == b.getBounds();
}

inline void verifyWholeHelpEverywhere (const juce::File& previews); // HelpLineWholeTextCheck.h, read at the end of this file

inline void verifyObservatoryHelpLine (const juce::File& previews)
{
    StatusLed readyLed;
    readyLed.setState (deriveLedState (true, 0, true, true, false));
    require (readyLed.getTooltip() == "Ready to record", "acknowledged Record without signal is ready");
    readyLed.setState (deriveLedState (true, 0, true, false, false));
    require (readyLed.getTooltip() == "Waiting for the recording pair.", "unacknowledged Record waits for its pair");
    require (i18n::translate ("Ready to record", i18n::Language::japanese) == juce::String::fromUTF8 (u8"記録の準備完了"),
             "ready Record has a short Japanese label");
    readyLed.setSize (7, 7); // the header's slot: the lamp stays round in it
    const auto lamp = readyLed.createComponentSnapshot (readyLed.getLocalBounds());
    require (lamp.getPixelAt (3, 3).getAlpha() > 200 && lamp.getPixelAt (0, 0).getAlpha() < 80
             && lamp.getPixelAt (6, 6).getAlpha() < 80, "the status lamp is round, not a clipped square");
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor processor (Processor::Role::Post);
    hypha::tests::prepareFixtureProcessor (processor, 48'000, 960);
    std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditorIfNeeded());
    auto* editor = dynamic_cast<KirinHyphaEditor*> (base.get());
    auto* view = editor != nullptr ? component<observatory::View> (*editor) : nullptr;
    require (editor != nullptr && view != nullptr, "the shipping editor opens for the help line");
    editor->setVisible (true);
    editor->setSize (900, 600);

    using observatory::Domain;
    using Page = analysis_navigation::Page;
    struct Shown { Domain domain; Page page; };
    const Shown pages[] { { Domain::level, Page::meters }, { Domain::time, Page::meters }, { Domain::time, Page::run },
                          { Domain::time, Page::attack }, { Domain::time, Page::perceptual }, { Domain::time, Page::absolute },
                          { Domain::frequency, Page::spectrum }, { Domain::space, Page::meters } };
    HelpLineTexts texts;
    int rowWidth = 900, statusWidth = 900;
    for (const auto& shown : pages)
    {
        view->onDomainChange (shown.domain);
        if (shown.page != Page::meters)
            (editor->*helpLineMember (HelpLinePage {})) (shown.page);
        const auto [row, status] = helpLineWidths (*view);
        rowWidth = juce::jmin (rowWidth, row);
        statusWidth = juce::jmin (statusWidth, status);
        require (addPointedHelps (*editor, texts) > 0, "every page has help in the line at 300%");
        addPairedFooterHelps (*view, texts);
    }
    // Exercise the actual SPACE pointer route with the real Record/LISTEN footer controls present.
    // Their status width is smaller than the idle full row; a fitting long-form help proves nothing here.
    for (const bool listen : { false, true })
    {
        view->onDomainChange (Domain::space);
        if (listen) { observatory::LiveCompareFooter state; state.active = true; view->setLiveCompareFooter (state); }
        else view->setRecordActive (true);
        require (view->footerControlsInUse(), "Record/LISTEN reserves its actual footer controls");
        const auto line = editor->helpLineAt (editor->getLocalPoint (view, view->bodyBounds().getCentre()));
        const auto width = helpLineWidths (*view).second;
        require (! line.wholeRow && line.text == "80 ms: vertical shared, horizontal difference",
                 "pointing at SPACE while operating Record/LISTEN selects the short axis explanation");
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        {
            const i18n::ScopedLanguage locale (language);
            const auto context = view->presentationContext();
            const auto font = labelFont (context, typography::TextRole::unit, typography::Composition::information);
            require (i18n::hasTranslation (line.text) && text_style::shownWidth (font, line.text) <= float (width),
                     "short SPACE explanation fits the actual occupied footer width in both languages");
            auto* bar = dynamic_cast<HelpLineBar*> (find (*editor, "help-line"));
            require (bar != nullptr, "shipping help bar exists");
            auto area = view->footerBounds(); area.setWidth (width + 16);
            bar->show (line.text, area, view->footerBounds(), context);
            require (bar->shownText() == line.text && bar->getWidth() - 16 == width,
                     "production help bar paints within the width measured with active controls");
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
            const auto directory = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_SPACE_TEST_DIR", {});
            if (directory.isNotEmpty())
            {
                auto output = juce::File (directory).getChildFile (juce::String ("help-") + (listen ? "listen-" : "record-")
                    + (language == i18n::Language::japanese ? "ja" : "en") + ".png").createOutputStream();
                require (output && juce::PNGImageFormat().writeImageToStream (image, *output), "occupied SPACE footer preview");
            }
            bar->show ({}, {}, {}, context);
        }
        texts.add (line.text, false);
        view->setRecordActive (false); view->setLiveCompareFooter ({});
    }
    addHelpsBeyondPointing (texts);
    const auto context = presentation::forEditor (900, 600);
    std::cout << "Help line: " << texts.row.size() << " helps in the footer row (" << rowWidth << " px), "
              << texts.footer.size() << " in the status (" << statusWidth << " px) at 300%" << std::endl;
    verifyWholeHelpEverywhere (previews);

    // Exercise the actual bar, not a pre-trimmed string or a text box with different metrics.
    auto* integratedBar = dynamic_cast<HelpLineBar*> (find (*editor, "help-line"));
    require (integratedBar != nullptr, "shipping I help bar exists");
    view->onDomainChange (Domain::level);
    auto footer = view->footerBounds();
    footer.setWidth (rowWidth + 16);
    for (const auto* side : { "POST. ", "PRE. ", "POST minus PRE. " })
    {
        const auto help = juce::String (side) + level_metrics::scopeHelp (level_metrics::Metric::integrated);
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        {
            const i18n::ScopedLanguage inLanguage (language);
            const auto font = labelFont (context, typography::TextRole::unit, typography::Composition::information);
            const auto shown = text_style::shownText (help);
            const auto unwrapped = text_style::shownWidth (font, help);
            integratedBar->show (help, footer, footer, context);
            text_style::ShownTextLog log;
            require (integratedBar->createComponentSnapshot (integratedBar->getLocalBounds()).isValid(),
                     "actual I help capture");
            const auto& painted = log.texts();
            if (language == i18n::Language::japanese && unwrapped > float (rowWidth))
            {
                require (help_line::validIntegratedBreak (shown, painted)
                         && painted[0].contains (juce::String::fromUTF8 (u8"再生した音")), "I wording survives one sentence-boundary break");
                const auto cut = shown.indexOf (juce::String::fromUTF8 (u8"ループ")) + 1;
                require (! help_line::validIntegratedBreak (shown,
                    { shown.substring (0, cut), shown.substring (cut) }), "mid-word break is rejected");
                require (log.areas().size() == 2 && ! log.areas()[0].intersects (log.areas()[1]),
                         "two actual unoccluded I help lines");
            }
            else
            {
                require (painted.size() == 1 && painted[0] == shown && unwrapped <= float (rowWidth),
                         "unchanged one-line I help fits without truncation");
            }
            std::cout << "I help " << side << (language == i18n::Language::japanese ? "JA " : "EN ")
                      << unwrapped << " ->";
            for (const auto& line : painted)
            {
                const auto px = text_style::shownWidth (font, line, text_style::LabelPolicy::fixed);
                require (px <= float (rowWidth), "actual I line uses at most the former single-line width");
                std::cout << " " << px;
            }
            std::cout << " / " << rowWidth << "px\n";
            integratedBar->show ({}, {}, {}, context);
        }
    }

    // The line replaces the bubble only where it is shown: 300% and above, not on REF's A or below 300%.
    // A pointer move over the editor marks it so; HoverHelpTooltipWindow then shows no bubble inside.
    const auto lineReplacesBubble = [&]
    {
        const auto now = juce::Time::getCurrentTime();
        editor->mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 1.0f, 0.0f,
                                             0.0f, 0.0f, 0.0f, editor, editor, now, {}, now, 0, false));
        return reference_ui::help::shownInLine (*view);
    };
    view->onDomainChange (Domain::level);
    require (lineReplacesBubble(), "at 300% the line replaces the bubble");
    editor->createComponentSnapshot (editor->getLocalBounds());
    // The graph above the figures changes size, so a figure is found by pointing across the window.
    const auto pointedAt = [&] (const char* words)
    {
        for (int y = 0; y < editor->getHeight(); y += 6)
            for (int x = 0; x < editor->getWidth(); x += 6)
                if (const auto line = editor->helpLineAt ({ x, y }); line.text.contains (words))
                {
                    std::cout << "I help: " << words << " is pointed at " << x << ", " << y << '\n';
                    return line;
                }
        return editor->helpLineAt ({ 0, 0 });
    };
    const auto plr = pointedAt ("(PLR)");
    require (plr.wholeRow && plr.text.contains ("Average song dynamics (PLR)") && plr.text.contains ("Compare PRE and POST"),
             "pointing at PLR says what it is and how it is used, across the footer row");
    const auto size = editor->helpLineAt (editor->getLocalArea (&view->sizeMenuAnchor(),
                                                                view->sizeMenuAnchor().getLocalBounds()).getCentre());
    require (! size.wholeRow && size.text == "Choose an exact editor size", "a footer control speaks in the status only");
    // A notice too long for the rail takes a row over MENU and size. While a help is shown, no end of
    // that notice stays beside it (seen in REAPER as a lone ending over MENU, 2026-12-24).
    {
        auto* bar = dynamic_cast<HelpLineBar*> (find (*editor, "help-line"));
        const auto shownWith = [&] (const char* word, bool help)
        {
            view->setFeedback (juce::String::repeatedString (word, 16));
            const auto footer = view->footerBounds();
            const auto area = footer.withRight (view->footerMenuSizeStart());
            const auto beside = view->footerNoticeBeside (area.getRight());
            require (! beside.isEmpty() && beside.getBottom() <= view->sizeMenuAnchor().getY(), "the notice row lies over the size control");
            if (help) bar->show ("Choose an exact editor size", area, footer, view->presentationContext(), {}, beside);
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
            bar->show ({}, {}, {}, view->presentationContext());
            return std::pair (image.getClippedImage (footer), image.getClippedImage (view->sizeMenuAnchor().getBounds()));
        };
        const auto one = shownWith ("abcdef ", true), other = shownWith ("fedcba ", true), open = shownWith ("abcdef ", false);
        require (sameHelpPixels (one.first, other.first) && ! sameHelpPixels (one.first, open.first), "a help leaves no part of the notice under it");
        require (sameHelpPixels (one.second, open.second), "the size control stays as it was while a help is shown");
        view->setFeedback ({});
    }
    if (previews != juce::File())
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        {
            const i18n::ScopedLanguage inLanguage (language);
            auto* bar = dynamic_cast<HelpLineBar*> (find (*editor, "help-line"));
            require (bar != nullptr, "the help line bar exists");
            (editor->*privateMember (SyncLanguage {})) (true);
            view->onDomainChange (Domain::level);
            const auto plr = pointedAt ("(PLR)");
            bar->showAboveControls (plr.text, view->footerBounds(), view->footerMenuSizeStart(),
                                    view->presentationContext(), plr.mark);
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
            auto output = previews.getChildFile (juce::String ("help-line-")
                + (language == i18n::Language::japanese ? "ja" : "en") + "-900.png").createOutputStream();
            require (output != nullptr && output->setPosition (0) && output->truncate().wasOk()
                         && juce::PNGImageFormat().writeImageToStream (image, *output), "help line preview PNG");
            bar->show ({}, {}, {}, presentation::forEditor (900, 600));
        }
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage inLanguage (language);
        for (int width : { 300, 375, 450, 600 })
        {
            editor->setSize (width, width * 2 / 3);
            require (editor->helpLineAt ({ 100, 150 }).text.isEmpty() && ! lineReplacesBubble(),
                     "compact sizes through 200% keep the bubble, not the line");
        }
    }
    editor->setSize (1350, 900);
    require (pointedAt ("Momentary loudness").text.contains ("Momentary loudness") && lineReplacesBubble(),
             "a magnified 300% shows the line too");
    editor->setSize (900, 600);
    view->onDomainChange (Domain::reference);
    require (editor->helpLineAt ({ 450, 300 }).text.isEmpty() && ! lineReplacesBubble(),
             "REF's A page and its access panel keep their bubbles");
    if (auto* panel = component<reference_ui::Component> (*editor))
        withReferenceShown (*editor, *panel, [&] { verifyReferenceHelpLine (*editor, *panel); });
    processor.editorBeingDeleted (editor);
    base.reset();
    processor.releaseResources();
}
}

#include "HelpLineWholeTextCheck.h"
