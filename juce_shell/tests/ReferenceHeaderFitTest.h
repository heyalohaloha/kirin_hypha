#pragma once
#include <memory>
#include "ReferenceADirectionTest.h"
#include "../src/HyphaReferenceCueSummary.h"
#include "../src/HyphaReferenceLegend.h"
#include "../src/HyphaReferenceVisualLayout.h"
#include "../src/HyphaReferenceRuntimeStatus.h"
#include "../src/HyphaReferenceStatusModel.h"
#include <algorithm>
#include <limits>

namespace hypha::tests::reference_text_repairs
{
// Inspect each header in isolation: a complete legend in the wider chart must
// not conceal an ellipsis in its narrower neighbour.
inline void verifyChartHeader (juce::Rectangle<float> cell, presentation::Context context,
                               const juce::String& detail)
{
    using reference_guide_contract::require;
    context.referenceCheck = true;
    text_style::ShownTextLog log;
    juce::Image image (juce::Image::ARGB, juce::roundToInt (cell.getRight()) + 1,
                       juce::roundToInt (cell.getBottom()) + 1, true);
    juce::Graphics g (image);
    const auto full = cell;
    reference_ui::paintReferenceHeader (g, cell, "LOW FREQUENCY", detail, context, reference_ui::AWindowControl::arrowWidth);
    for (const auto& label : reference_ui::referenceLegendParts (detail))
    {
        const auto translated = text_style::shownText (label);
        const auto compact = [] (const juce::String& text) { return text.removeCharacters (" \t\r\n"); };
        int first = -1, last = -1;
        for (int start = 0; start < log.texts().size() && first < 0; ++start)
        {
            juce::String combined;
            for (int end = start; end < log.texts().size(); ++end)
            {
                combined += compact (log.texts()[end]);
                if (combined == compact (translated)) { first = start; last = end; break; }
                if (!compact (translated).startsWith (combined)) break;
            }
        }
        require (first >= 0, "each chart keeps its whole source label: " + translated
            + " in " + juce::String (full.getWidth()) + " px; drew " + log.texts().joinIntoString (" | "));
        auto area = log.areas()[static_cast<size_t> (first)];
        for (int line = first + 1; line <= last; ++line) area = area.getUnion (log.areas()[static_cast<size_t> (line)]);
        const auto font = labelFont (context, typography::TextRole::legend, typography::Composition::visualization);
        const auto actualFont = requiresJapaneseGlyphs (translated) ? nativeTextFontLike (font) : font;
        const auto requiredHeight = text_style::shownWidth (font, label) <= area.getWidth()
            ? actualFont.getHeight() : text_style::shownWrappedHeight (label, font, int (area.getWidth()));
        require (requiredHeight <= area.getHeight() + 0.1f,
                 "the actual legend box holds all lines: " + translated + " at " + area.toString()
                    + ", needs " + juce::String (requiredHeight));
        require (area.getY() >= full.getY() && area.getBottom() <= cell.getY(), "legend ink stays above the plot");
    }
    require (log.texts().contains (text_style::shownText ("LOW FREQUENCY")), "the complete chart title is visible");
    require (cell.getHeight() >= 24, "the complete header retains a usable plot");
}

inline void verifyHeaderLayouts (reference_ui::Component& panel, reference_ui::State state,
                                presentation::Context context = presentation::forEditor (900, 600))
{
    context.referenceCheck = true;
    for (const auto* layout : {"auto", "equal", "main"})
    {
        state.presentationLayout = layout; panel.setState (state);
        const auto area = panel.observationWindowBounds().toFloat();
        reference_guide_contract::require (!area.isEmpty(), "the real C page exposes its configured charts");
        for (int count = 1; count <= (context.density == observatory::Density::standard ? 1 : 3); ++count)
        {
            const auto cells = reference_ui::referenceVisualCells (area, count, layout);
            for (int index = 0; index < count; ++index)
                verifyChartHeader (cells[static_cast<size_t> (index)], context,
                                   reference_ui::cueChartLegend (cells[static_cast<size_t> (index)], "LOW FREQUENCY", state, context));
        }
    }
    // A source label can exceed one row at a narrow capacity boundary. Exercise
    // wrapping directly; the expected phrase comes from the observation, not a fit formula.
    for (const int width : {100, 150})
        verifyChartHeader ({0, 0, float (width), 200}, context, "A LAST 180 s / C CHORUS / LEVEL NOT MATCHED");
}

inline void verifyRegularHeaderSizes()
{
    juce::StringArray wideChartFailures;
    int wideChartMeasurements = 0;
    for (const auto language : {i18n::Language::english, i18n::Language::japanese})
    {
        i18n::ScopedLanguage scoped (language);
        for (const auto size : observatory::sizePresets)
        {
            const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
            auto& shell = *shellHeap;
            shell.setSize (size.width, size.height); shell.setDomain (observatory::Domain::reference);
            shell.setExternalAnalysisBodyActive (true);
            auto state = a_direction::checkState(); state.blindLargeScreen = true;
            state.viewBindings = {"spectrum_full", "spectrum_low"}; state.cuePart = reference_audition::CuePart::chorus;
            state.cueLoudness = state.aWindowLoudness = std::numeric_limits<double>::quiet_NaN();
            reference_ui::Component panel;
            const auto context = presentation::forEditor (size.width, size.height);
            shell.addAndMakeVisible (panel);
            panel.setPresentationContext (context); panel.setBounds (shell.analysisBodyBounds());
            panel.setState (state);
            const auto frame = panel.observationWindowBounds();
            if (size.width == 450)
            {
                using reference_guide_contract::require;
                std::cout << "REF_C_150 chart=" << frame.toString()
                          << " body=" << shell.analysisBodyBounds().toString() << '\n';
                require (frame.getHeight() >= 96,
                    "150% real shell body preserves 96 px for the requested C chart: " + frame.toString());
                const auto* song = panel.findChildWithID ("reference-check-song");
                const auto* view = panel.findChildWithID ("reference-check-choice");
                const auto* details = panel.findChildWithID ("reference-check-details");
                require (song && song->isVisible() && song->getWidth() > 0
                         && view && view->isVisible() && view->getWidth() > 0
                         && details && details->isVisible() && details->getWidth() > 0,
                         "150% keeps C SONG, VIEW and DETAILS reachable");
                require (song->getRight() <= view->getX() &&
                         ! frame.intersects (song->getBounds()) && ! frame.intersects (view->getBounds())
                         && ! frame.intersects (details->getBounds()),
                         "150% C selector and details hit areas stay out of its graph");
                auto* toggle = dynamic_cast<juce::Button*> (panel.findChildWithID ("reference-check-details"));
                require (toggle && toggle->getWidth() == 68 && toggle->getWantsKeyboardFocus(),
                         "the 150% Details entry uses the real keyboard-accessible 68px slot");
                const auto detailsSlot = toggle->getBounds();
                std::function<void(int)> menuReply;
                int menuItems = 0;
                std::unique_ptr<juce::PopupMenu> menuCopy;
                panel.presentCompactChartMenu = [&] (juce::PopupMenu menu, const juce::PopupMenu::Options&, std::function<void(int)> choice)
                {
                    menuItems = menu.getNumItems();
                    menuCopy = std::make_unique<juce::PopupMenu> (std::move (menu));
                    menuReply = std::move (choice);
                };
                const auto pickChartItem = [&] (int result)
                {
                    toggle->onClick();
                    require (menuReply && menuItems >= 3 && menuItems <= 4, "the real Details entry offers both charts and Close");
                    auto callback = std::exchange (menuReply, {});
                    callback (result);
                };
                const auto verifyPlaybackRail = [&]
                {
                    const auto* loop = panel.findChildWithID ("reference-loop");
                    const auto* follow = panel.findChildWithID ("reference-follow-a");
                    const auto* cue = panel.findChildWithID ("reference-compare");
                    require (loop && follow && cue && loop->isVisible() && follow->isVisible() && cue->isVisible(),
                             "150% keeps LOOP, FOLLOW A and the CUE/SONG switch available");
                    std::cout << "REF_C_150_RAIL loop=" << loop->getBounds().toString()
                              << " follow=" << follow->getBounds().toString()
                              << " cue=" << cue->getBounds().toString() << '\n';
                    require (loop->getRight() <= follow->getX() && follow->getRight() <= cue->getX(),
                             "150% LOOP / FOLLOW A and CUE have non-overlapping bounds");
                    for (const auto* control : { loop, follow })
                    {
                        const auto* hit = panel.getComponentAt (control->getBounds().getCentre());
                        require (hit == control || control->isParentOf (hit),
                                 "150% centre reaches " + control->getComponentID() + "; actual "
                                     + (hit ? hit->getComponentID() : juce::String ("none")));
                    }
                    const auto* cueChoice = cue->findChildWithID ("reference-compare-cue");
                    require (cueChoice && cueChoice->getTitle() == "CUE 1:02-1:32",
                             "the compact CUE switch retains the full Cue timing in its accessible title");
                };
                verifyPlaybackRail();
                int playbackRequests = 0;
                panel.onSelectB = [&] { ++playbackRequests; };
                toggle->onClick();
                require (panel.state().checkDetailsOpen && toggle->getBounds() == detailsSlot
                             && ! panel.observationWindowBounds().intersects (detailsSlot),
                         "150% Chart reuses the exact Details slot outside the plot");
                require (panel.getComponentAt (detailsSlot.getCentre()) == toggle,
                         "150% Chart menu keeps a real centre hit target");
                verifyPlaybackRail();
                pickChartItem (2);
                const auto second = panel.observationWindowBounds();
                std::cout << "REF_C_150_SECOND index=" << panel.state().checkChartIndex
                          << " chart=" << second.toString() << " status=" << panel.footerStatusStrip().getBounds().toString()
                          << " playbackRequests=" << playbackRequests << std::endl;
                require (panel.state().checkChartIndex == 1, "the second menu item selects the LOW chart");
                require (playbackRequests == 0, "selecting the second chart never requests playback");
                require (second.getHeight() >= 96 && ! second.intersects (panel.footerStatusStrip().getBounds()),
                         "the second chart keeps 96 px clear of the status row: " + second.toString());
                pickChartItem (0);
                require (panel.state().checkChartIndex == 1 && panel.state().checkDetailsOpen,
                         "cancel/Esc keeps the selected chart and Details open");
                pickChartItem (1);
                require (panel.state().checkChartIndex == 0, "the first chart is reachable again");
                pickChartItem (100);
                require (! panel.state().checkDetailsOpen && toggle->getBounds() == detailsSlot,
                         "Close returns to Details in the same slot");
                panel.onSelectB = {};
                const auto headerText = a_direction::drawnTexts (panel);
                require (! headerText.contains (text_style::shownText ("REFERENCE")),
                         "150% C paints no legacy heading behind the in-field selectors");
                auto offered = state;
                offered.bSelected = offered.audibleHeard = true;
                offered.tracking = reference_audition::TrackingState::fixed;
                offered.audibleComparisonSlot = 2;
                offered.appliedGainDb = 3.3;
                offered.peakShortfallDb = 5.8;
                offered.gainLimited = true;
                offered.action = { reference_ui::ActionKind::lowerAAndPlay, { 2, -9.1, "id", 1, 1 } };
                offered.actionText = "LOWER A 9.1 dB";
                panel.setState (offered);
                toggle->onClick();
                require (panel.state().checkDetailsOpen, "two-line approval is exercised with Details open");
                verifyPlaybackRail();
                const auto* action = panel.footerStatusStrip().findChildWithID ("reference-action");
                require (action && action->isVisible() && panel.footerStatusStrip().getHeight() == 36,
                         "150% fixture reaches the actual two-line C approval, not ordinary chart geometry");
                const auto stressed = panel.observationWindowBounds();
                std::cout << "REF_C_150_NOTICE chart=" << stressed.toString()
                          << " body=" << shell.analysisBodyBounds().toString()
                          << " denseStatus=" << panel.denseStatusCChart() << '\n';
                require (panel.denseStatusCChart() && stressed.getHeight() >= 96,
                         "150% C preserves its two-line approval and 96 px plot: " + stressed.toString());
                auto following = offered;
                following.followA = true;
                panel.setState (following);
                double offset = 0.0;
                panel.onNudgeFollow = [&] (int slot, double by)
                {
                    require (slot == 2, "popup nudge stays in C");
                    offset += by;
                    following.followOffsetSeconds = offset;
                    panel.setState (following);
                };
                panel.onResetFollow = [&] (int slot)
                {
                    require (slot == 2, "popup reset stays in C");
                    offset = following.followOffsetSeconds = 0.0;
                    panel.setState (following);
                };
                toggle->onClick();
                require (menuReply && menuCopy && menuItems >= 4, "FOLLOW A exposes one Offset row in Chart");
                juce::PopupMenu::MenuItemIterator items (*menuCopy);
                juce::PopupMenu::CustomComponent* offsetRow = nullptr;
                while (items.next())
                    if (items.getItem().itemID == 101) offsetRow = items.getItem().customComponent.get();
                require (offsetRow != nullptr, "Offset row is a live non-closing custom component");
                int offsetWidth = 0, offsetHeight = 0;
                offsetRow->getIdealSize (offsetWidth, offsetHeight);
                offsetRow->setVisible (true);
                offsetRow->setSize (offsetWidth, offsetHeight);
                auto offsetButton = [&] (const char* id)
                {
                    auto* button = dynamic_cast<juce::TextButton*> (offsetRow->findChildWithID (id));
                    require (button && button->getWantsKeyboardFocus() && ! button->getBounds().isEmpty()
                        && offsetRow->getComponentAt (button->getBounds().getCentre()) == button,
                        juce::String ("Offset popup hit and tab: ") + id);
                    return button;
                };
                auto* back = offsetButton ("chart-offset-back");
                auto* reset = offsetButton ("chart-offset-reset");
                auto* ahead = offsetButton ("chart-offset-ahead");
                require (back->getRight() <= reset->getX() && reset->getRight() <= ahead->getX(),
                         "popup Offset controls have disjoint hit rectangles");
                back->onClick();
                require (offset < 0.0 && reset->getButtonText() == reference_ui::followOffsetText (offset) && menuReply,
                         "popup minus updates live value without closing");
                ahead->onClick();
                require (std::abs (offset) < 0.001 && menuReply, "popup plus uses the existing nudge");
                ahead->onClick();
                reset->onClick();
                require (std::abs (offset) < 0.001 && menuReply, "popup value uses the existing reset");
                require (panel.footerStatusStrip().getHeight() == 36 && panel.observationWindowBounds().getHeight() >= 96,
                         "FOLLOW with Chart and two-line approval also preserves the 36px notice and 96px plot");
                auto other = following; other.cueId = "different-cue";
                panel.setState (other);
                panel.setState (following);
                ahead->onClick();
                require (std::abs (offset) < 0.001, "stale popup cannot adjust after cue changes away and back");
                menuReply = {};
                menuCopy.reset();
                panel.onNudgeFollow = {};
                panel.onResetFollow = {};
                panel.setState (state);
            }
            if (size.width == 600)
            {
                using reference_guide_contract::require;
                auto* entry = dynamic_cast<juce::Button*> (panel.findChildWithID ("reference-check-details"));
                require (entry != nullptr && entry->isVisible() && ! entry->getBounds().isEmpty()
                             && ! panel.observationWindowBounds().intersects (entry->getBounds()),
                         "200% C offers the other charts from the same entry as 150%");
                std::function<void(int)> reply;
                int items = 0;
                panel.presentCompactChartMenu = [&] (juce::PopupMenu menu, const juce::PopupMenu::Options&, std::function<void(int)> choice)
                { items = menu.getNumItems(); reply = std::move (choice); };
                entry->onClick();
                require (reply && items == 2, "200% Chart lists both charts and has no Details to close");
                std::exchange (reply, {}) (2);
                require (panel.state().checkChartIndex == 1, "200% Chart shows the chosen second chart");
                const auto directory = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_REFERENCE_REVIEW_DIR", {});
                if (directory.isNotEmpty())
                {
                    const auto file = juce::File (directory).getChildFile (
                        juce::String (language == i18n::Language::japanese ? "ja_" : "en_") + "c-200-chart.png");
                    file.deleteFile();
                    juce::FileOutputStream output (file);
                    const auto image = shell.createComponentSnapshot (shell.getLocalBounds(), true, 2.0f);
                    require (juce::PNGImageFormat().writeImageToStream (image, output), "200% C preview");
                }
                auto following = state; following.followA = true;
                panel.setState (following);
                entry->onClick();
                require (reply && items >= 3, "200% Chart also carries the FOLLOW A offset");
                std::exchange (reply, {}) (0);
                panel.setState (state);
            }
            if (size.width == 600 || size.width == 900)
            {
                // The wide C contract is the outer frame, in logical pixels, with the regular header.
                const int minimum = size.width == 600 ? 180 : 340;
                const auto lang = language == i18n::Language::japanese ? "JA" : "EN";
                const auto geometry = " width=" + juce::String (size.width) + " locale=" + lang
                    + " body=" + shell.analysisBodyBounds().toString() + " chart=" + frame.toString();
                std::cout << "REF_CHART_OUTER" << geometry << " pixels=" << frame.getHeight() << '\n';
                ++wideChartMeasurements;
                if (frame.isEmpty() || frame.getHeight() < minimum)
                    wideChartFailures.add ("C real shell chart needs " + juce::String (minimum) + " px:" + geometry);
            }
            if (! frame.isEmpty()) verifyHeaderLayouts (panel, state, context);
            else reference_guide_contract::require (! panel.detailedLayout(), "only compact pages omit the C chart");
        }
    }
    reference_guide_contract::require (wideChartMeasurements == 4, "C wide chart covers both sizes and languages");
    reference_guide_contract::require (wideChartFailures.isEmpty(), wideChartFailures.joinIntoString (" | "));
}

inline void exportHeaderSnapshots (const juce::File& directory,
                                  std::vector<observatory::EditorSize> sizes)
{
    using reference_guide_contract::require;
    require (directory.createDirectory().wasOk(), "create chart evidence directory");
    for (const auto size : observatory::sizePresets)
        if (std::none_of (sizes.begin(), sizes.end(), [&] (const auto& item) { return item.width == size.width; }))
            sizes.push_back ({size.width, size.height});
    for (const auto language : {i18n::Language::english, i18n::Language::japanese})
    {
        i18n::ScopedLanguage scoped (language);
        for (const auto size : sizes)
            for (const auto* layout : {"equal", "main"})
            {
                const auto viewport = observatory::displayViewport (size.width, size.height);
                const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
                auto& shell = *shellHeap;
                shell.setSize (viewport.width, viewport.height); shell.setDomain (observatory::Domain::reference);
                shell.setExternalAnalysisBodyActive (true);
                auto state = a_direction::checkState(); state.blindLargeScreen = true;
                state.viewBindings = {"spectrum_full", "spectrum_low"}; state.presentationLayout = layout;
                state.cuePart = reference_audition::CuePart::chorus;
                state.cueLoudness = state.aWindowLoudness = std::numeric_limits<double>::quiet_NaN();
                reference_ui::Component panel;
                panel.setPresentationContext (presentation::forEditor (viewport.width, viewport.height));
                shell.addAndMakeVisible (panel); panel.setBounds (shell.analysisBodyBounds()); panel.setState (state);
                juce::Image image (juce::Image::ARGB, size.width, size.height, true);
                juce::Graphics g (image);
                g.addTransform (juce::AffineTransform::scale (float (size.width) / viewport.width));
                shell.paintEntireComponent (g, true);
                const auto file = directory.getChildFile ((language == i18n::Language::japanese ? "ja-" : "en-")
                    + juce::String (size.width) + "x" + juce::String (size.height) + "-" + layout + ".png");
                auto output = file.createOutputStream();
                require (output && juce::PNGImageFormat().writeImageToStream (image, *output), "write the complete C page at its actual output size");
            }
    }
}

struct OpenReferenceProof
{
    juce::Image image;
    bool containsWholeLabel {}, containsWholeStatus {}, statusInPanel {};
    int buttonWidth {}, buttonTop {};
    float labelWidth {};
    bool clickReachesAction {};
    int panelWidth {};
};

inline OpenReferenceProof renderOpenReference (int width, i18n::Language lang, bool inCheck = true)
{
    const i18n::ScopedLanguage current (lang);
    const auto height = width * 2 / 3;
    const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
    auto& shell = *shellHeap;
    shell.setSize (width, height);
    shell.setDomain (observatory::Domain::reference);
    shell.setExternalAnalysisBodyActive (true);
    shell.setCompactReferenceNotices (width == 300);
    reference_ui::Component panel;
    panel.setPresentationContext (presentation::forEditor (width, height));
    shell.addAndMakeVisible (panel);
    panel.setBounds (shell.analysisBodyBounds());
    auto state = a_direction::checkState();
    state.comparisonSlot = inCheck ? 2 : 3;
    state.osOnline = true;
    state.viewBindings.clear();
    reference_audition::Snapshot runtime;
    if (inCheck) runtime.presetSelectionStatus = "preset_setup_required";
    else runtime.candidatePreparationStatus = "request_invalid";
    const auto shown = reference_ui::runtimeStatus (runtime, state);
    reference_guide_contract::require (shown.action.kind == reference_ui::ActionKind::openReference,
                                       "fixture uses the real Reference action");
    state.action = shown.action;
    state.actionText = shown.actionText;
    state.status = shown.status;
    state.kirinOsRequest = shown.request;
    panel.setState (state);
    if (!inCheck && !shell.statusStripFolded() && !shell.statusStripBounds().isEmpty()
        && !panel.wantsReferenceStatusInPanel())
    {
        panel.setStatusInFooter (true);
        auto& strip = panel.footerStatusStrip();
        shell.addAndMakeVisible (strip);
        strip.setInFooter (true);
        strip.setBounds (shell.statusStripBounds());
    }
    auto* button = dynamic_cast<juce::Button*> (panel.footerStatusStrip().findChildWithID ("reference-action"));
    reference_guide_contract::require (button && button->isVisible() && button->getButtonText() == "OPEN REFERENCE",
                                       "runtime opens Reference, not a different destination");
    auto context = presentation::forEditor (width, height);
    context.referenceCheck = inCheck;
    context.referenceCompact = width == 300;
    const auto font = labelFont (context, typography::TextRole::action, typography::Composition::information);
    const auto status = text_style::shownText (reference_ui::referenceStatusLine (panel.state(), panel.statusInFooter()).text);
    const auto expected = lang == i18n::Language::japanese
        ? juce::String::fromUTF8 (u8"Kirin OSのReferenceを開く") : juce::String ("OPEN REFERENCE");
    text_style::ShownTextLog log;
    auto image = shell.createComponentSnapshot (shell.getLocalBounds());
    int clicks = 0;
    panel.onAction = [&clicks] { ++clicks; };
    if (button->onClick) button->onClick();
    return { std::move (image), log.texts().contains (expected), status.isNotEmpty() && log.texts().contains (status),
             !panel.statusInFooter(), button->getWidth(), button->getY(),
             text_style::shownWidth (font, button->getButtonText()), clicks == 1, panel.panelArea().getWidth() };
}

inline void verifyOpenReferenceFits ()
{
    using reference_guide_contract::require;
    for (const auto lang : { i18n::Language::japanese, i18n::Language::english })
        for (const int width : { 300, 600, 900 })
            for (const bool check : { true, false })
            {
                const auto row = renderOpenReference (width, lang, check);
                require (row.image.isValid() && row.containsWholeLabel && row.clickReachesAction
                         && row.labelWidth + 12 <= row.buttonWidth,
                         "Open Reference fits its actual button at " + juce::String (width)
                         + " px, label " + juce::String (row.labelWidth) + " vs button "
                         + juce::String (row.buttonWidth) + " px");
                if (width == 300 && !check && lang == i18n::Language::japanese)
                    // Product rule: its own row only when the action needs over half the panel (Windows' Japanese face fits beside it, 12-18).
                    require (row.buttonTop >= 18 || row.labelWidth + 24.0f <= row.panelWidth / 2.0f,
                             "the small Japanese action leaves a separate status line");
                if (width == 600 && !check)
                    require (row.statusInPanel && row.buttonTop >= 18 && row.containsWholeStatus,
                             "600 px B shows its entire status above its unchanged Open Reference button");
            }
}
}
