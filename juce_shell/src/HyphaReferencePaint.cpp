#include "HyphaReferenceComponent.h"
#include "HyphaReferenceCheckNow.h"
#include "HyphaReferenceChartFirstGeometry.h"
#include "HyphaReferenceCompactBalance.h"
#include "HyphaReferenceWindowMaterial.h"

#include "HyphaMainFrame.h"
#include "HyphaReferenceSelectorLookAndFeel.h"
#include "HyphaReferenceMetricPainter.h"
#include "HyphaReferenceVisuals.h"
#include "HyphaReferenceBalance.h"
#include "HyphaReferenceStatusModel.h"
#include "HyphaReferenceDisplayText.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaReferenceVersionRows.h"

#include <algorithm>
#include <utility>

namespace hypha::reference_ui
{
void Component::paint (juce::Graphics& g)
{
    lastGuideFit = {};
    const help::Collector collect (helpRegions);  // 描く図が添える説明の場所（HyphaReferenceHelp.h）
    getProperties().set (help::shownInLineProperty, helpInLine());  // 部品の説明も吹き出しでなく下の行に
    const key_light::Scope light (*this);
    window_material::paintOuter (g, observationWindowBounds().toFloat());
    if (dragActive)
    {
        g.setColour (COL_NORMAL.withAlpha (0.65f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2), 4.0f, 1.0f);
    }
    auto area = panelArea();
    if (denseStatusCChart()) area = area.expanded (0, 2);
    auto header = area.removeFromTop (panelHeaderHeight());
    // 2026-10-04：始めた VERSION BLIND は、エディターが PRE/POST Blind と同じ画面で窓全体に出す
    // （HyphaVersionBlindScreen.h）。その間 REF は何も描かない（曲名・図・状態の文は手がかりになる。R-28）。
    if (isBlindSession (current.blindPhase)) return;
    if (chartFirstB() && ! comparisonView.isVisible())
    {
        if (connectionStatus.isVisible())
        {
            g.setColour (current.osOnline ? COL_LED_BLUE : COL_MUTED);
            g.fillEllipse (static_cast<float> (connectionStatus.getX() - 4), static_cast<float> (connectionStatus.getBounds().getCentreY() - 2), 4.0f, 4.0f);
        }
        paintReferenceBalance (g, balanceBounds.toFloat(), current, presentationContext, true);
        return;
    }
    if (guideShown && targetBar.isVisible() && ! current.libraryReceived) {} // Leave the initial guide clear.
    else if (checkPage() || versionPage()) { area.removeFromTop (panelGap() + checkTabsHeight()); paintCheckPageLabels (g); }
    else if (rolePage() && current.comparisonSlot == 3)
    {
        area.removeFromTop (panelGap());  // REFERENCE SET と曲はボタンの段
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (labelFont (presentationContext, typography::TextRole::unit, typography::Composition::information));
        for (const auto& [box, text] : { std::pair<const juce::ComboBox*, const char*> { &songSetBox, "REFERENCE SET" }, { &songBox, "B / REF" } })
            if (box->isVisible() || selectionVisible (*box))
                text_style::drawEllipsized (g, text, box->getBounds().withY (box->getY() - 17).withHeight (15), juce::Justification::centredLeft);
    }
    else if (presentationContext.referenceCheck && ! checkPage()
             && (! detailedLayout() || presentationContext.density == observatory::Density::observatory))
    {
        if (detailedLayout()) area.removeFromTop (6);
        else area.removeFromTop (panelGap() + panelPickerHeight());
    }
    else if (current.separateComparisons)
    {
        area.removeFromTop ((selectionVisible (presetBox) || selectionVisible (cueBox) ? (detailedLayout() ? 38 : panelPickerHeight()) : 0)
                            + panelGap() + (detailedLayout() ? 40 : panelPickerHeight()));
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (labelFont (presentationContext, typography::TextRole::unit,
                              typography::Composition::information));
        const auto label = [&] (const juce::ComboBox& box, const juce::String& text)
        {
            if (! box.isVisible()) return;  // 隠れた選択欄の見出しは描かない（前の配置の位置に残さない）
            auto bounds = box.getBounds();
            if (detailedLayout()) bounds = bounds.withY (bounds.getY() - 17).withHeight (15);
            else bounds = bounds.withX (bounds.getX() - 14).withWidth (12);
            text_style::drawEllipsized (g, text, bounds, juce::Justification::centredLeft);
        };
        const bool referenceView = current.comparisonSlot == 3;
        if (referenceView)
        {
            if (! presentationContext.referenceCompact)
            { label (songSetBox, detailedLayout() ? "REFERENCE SET" : "S"); label (songBox, detailedLayout() ? "B / REF" : "B"); }
        }
        else { label (versionBox, detailedLayout() ? "V / VERSION" : "V"); label (checkBox, detailedLayout() ? "C / CHECK" : "C"); }
        if (detailedLayout() && ! guideShown && ! referenceView) paintSourceHints (g);
        if (detailedLayout()) { if (selectionVisible (presetBox)) label (presetBox, "PRESET"); if (selectionVisible (cueBox)) label (cueBox, "CUE"); }
    }
    else if (detailedLayout())
    {
        auto selectors = area.removeFromTop (50);
        const int gap = 5;
        const int columnWidth = (selectors.getWidth() - gap * 3) / 4;
        const auto drawSelectorLabel = [this, &g] (juce::Rectangle<int> cell,
                                             const juce::String& text)
        {
            g.setColour (COL_MUTED.withAlpha (0.82f));
            g.setFont (labelFont (presentationContext, typography::TextRole::metricLabel,
                                  typography::Composition::information));
            text_style::drawText (g, text, cell.removeFromTop (15), juce::Justification::centredLeft);
        };
        drawSelectorLabel (selectors.removeFromLeft (columnWidth), "PRESET");
        selectors.removeFromLeft (gap);
        drawSelectorLabel (selectors.removeFromLeft (columnWidth), "CHECK");
        selectors.removeFromLeft (gap);
        drawSelectorLabel (selectors.removeFromLeft (columnWidth), "B SOURCE");
        selectors.removeFromLeft (gap);
        drawSelectorLabel (selectors, "CUE");
    }
    else if (! detailedLayout()
             && (selectionVisible (presetBox) || selectionVisible (checkBox) || selectionVisible (candidateBox)))
    {
        if (selectionVisible (presetBox)) area.removeFromTop (panelPickerHeight());
        area.removeFromTop (panelGap());
        auto selector = area.removeFromTop (panelPickerHeight());
        g.setColour (COL_TEXT_TERTIARY.withAlpha (0.92f));
        g.setFont (labelFont (presentationContext, typography::TextRole::metricLabel,
                              typography::Composition::information));
        constexpr int gap = 5;
        if (selectionVisible (checkBox) && selectionVisible (candidateBox))
        {
            auto checkSelector = selector.removeFromLeft ((selector.getWidth() - gap) * 5 / 12);
            selector.removeFromLeft (gap);
            text_style::drawEllipsized (g, "CHECK", checkSelector.removeFromLeft (38),
                                        juce::Justification::centredLeft);
            text_style::drawEllipsized (g, "B", selector.removeFromLeft (10),
                                        juce::Justification::centredLeft);
        }
        else
        {
            text_style::drawEllipsized (g, selectionVisible (checkBox) ? "CHECK" : "B SOURCE",
                                        selector.removeFromLeft (selectionVisible (checkBox) ? 38 : 64),
                                        juce::Justification::centredLeft);
        }
    }
    const int controlsWidth = comparisonButtonWidth() * (current.separateComparisons ? 4 : 2)
        + (current.separateComparisons ? 9 : 3);
    header.removeFromRight (controlsWidth + 32);
    const bool midCheck = presentationContext.referenceCheck && presentationContext.density == observatory::Density::observatory;

    const auto navigationHeight = juce::roundToInt (typography::resolve (
        presentationContext, typography::TextRole::navigation,
        typography::Composition::information).lineHeight);
    if (! midCheck && ! standardCheckChart() && ! presentationContext.referenceCompact && ! rolePage() && ! (versionPage() && detailedLayout()))
    {
        g.setColour (presentationContext.referenceCheck ? COL_NORMAL : COL_FLORA.withAlpha (0.86f));
        g.setFont (labelFont (presentationContext, typography::TextRole::navigation, typography::Composition::information));
        text_style::draw (g, "REFERENCE", header.removeFromTop (navigationHeight), presentationContext,
                          typography::TextRole::navigation, juce::Justification::centredLeft,
                          1, typography::Composition::information);
        g.setColour (COL_OBSERVATORY_VALUE);
        const auto title = current.title.isNotEmpty() ? current.title
            : current.separateComparisons && current.comparisonSlot == 1 ? juce::String { "VERSION" }
            : current.checkLabel;
        g.setFont (displayTextFont (title, presentationContext, typography::TextRole::body, typography::Composition::information));
        if (! shortPanel() && ! versionPage()) text_style::drawEllipsized (g, title, header, juce::Justification::centredLeft);
    }

    if (presentationContext.referenceCheck && ! checkPage()
        && (! detailedLayout() || presentationContext.density == observatory::Density::observatory)
        && (! presentationContext.referenceCompact || detailsOpen))
    {
        area.removeFromTop (panelPickerHeight());
    }
    if (showCheckPurpose (area))
    {
        g.setColour (COL_NORMAL);
        const auto row = area.removeFromTop (checkPurposeRowHeight());
        for (const auto& text : checkNowCandidates())
        {
            const auto font = minimumLabelFont (displayTextFont (text, presentationContext, detailedLayout() ? typography::TextRole::body
                : typography::TextRole::readout, typography::Composition::information),
                current.audibleComparisonSlot != 2 ? 14.f : presentationContext.logicalWidth >= 1000 ? 24.f : 16.f);
            if (text_style::shownWidth (font, text, text_style::LabelPolicy::fixed) <= static_cast<float> (row.getWidth()))
            {
                g.setFont (minimumLabelFont (font, presentationContext.logicalWidth >= 1000 ? 24.f : 16.f));
                text_style::drawText (g, text, row.toFloat(), juce::Justification::centredLeft, false, text_style::LabelPolicy::fixed);
                break;
            }
        }
    }
    area.removeFromTop (observationTopGap (area));
    // 状態の行は StatusStrip が描く（300% の B・C・V では足元の段、ほかは REF の一番下。HyphaReferenceStatusRow.cpp）。
    const bool rowInPanel = keepPanelStatus (area);
    auto statusArea = rowInPanel ? area.removeFromBottom (statusRowHeight()) : juce::Rectangle<int> {};
    if (connectionStatus.isVisible())
    {
        g.setColour (current.osOnline ? COL_LED_BLUE : COL_MUTED);
        const bool sharedOsRail = (versionPage() || current.comparisonSlot == 2) && detailedLayout();
        const auto centre = sharedOsRail ? static_cast<float> (connectionStatus.getBounds().getCentreY()) : 12.0f;
        g.fillEllipse (static_cast<float> (connectionStatus.getX() - 4), centre - 2.0f, 4.0f, 4.0f);
    }
    const auto side = current.separateComparisons ? roleLetter (current.comparisonSlot) : "B";
    const bool statusShown = statusLineShown();
    if (guideShown)
    {
        const bool footerFree = rowInPanel && ! statusShown && ! blindButton.isVisible();
        lastGuideFit = paintGuide (g, footerFree ? area.getUnion (statusArea) : area, guide (current),
                                   presentationContext);
        return;
    }

    if (! songList.isVisible() && ! comparisonView.isVisible() && current.separateComparisons && current.comparisonSlot == 3)
    {
        if (presentationContext.referenceCompact && targetBar.isExpanded() && playbackButtons[1].isVisible())
            area.setRight (juce::jmax (area.getX(), playbackButtons[0].getX() - 3));
        paintCompactBalance (g, area, current, presentationContext, targetBar.isExpanded());
    }
    else if (! comparisonView.isVisible() && current.separateComparisons && current.comparisonSlot == 2 && listeningCheck())
        paintListeningPanel (g, paintCheckFooter (g, area));
    else if (presentationContext.referenceCheck && presentationContext.density == observatory::Density::observatory
             && ! current.viewBindings.empty() && ! comparisonView.isVisible())
    {
        if (! current.viewBindings.empty() && current.viewBindings.front() == "spectrum_low"
            && area.getHeight() >= 18 + 96 + 2 * main_frame::insetFor (presentationContext))
            paintBandSummary (g, area.removeFromBottom (18), current, presentationContext);
        if (observationArea.getHeight() < 96 || ! paintConfiguredReferenceViews (g, observationArea.toFloat(), current, presentationContext))
        {
            g.setColour (COL_NORMAL);
            text_style::draw (g, i18n::tr ("Graph is unavailable."), area, presentationContext, typography::TextRole::readout,
                              juce::Justification::centred, 1, typography::Composition::information);
        }
    }
    else if (standardCheckChart() && ! observationWindowBounds().isEmpty() && ! comparisonView.isVisible())
    {
        if (! paintConfiguredReferenceViews (g, observationArea.toFloat(), current, presentationContext))
        {
            g.setColour (COL_NORMAL);
            text_style::draw (g, i18n::tr ("Graph is unavailable."), observationArea, presentationContext,
                              typography::TextRole::readout, juce::Justification::centred, 1,
                              typography::Composition::information);
        }
        (void) paintCheckFooter (g, area);
    }
    else if (detailedLayout())
    {
        if (songList.isVisible()) paintReferenceBalance (g, balanceBounds.toFloat(), current, presentationContext);
        else if (!comparisonView.isVisible()
            && !paintConfiguredReferenceViews (g, observationArea.toFloat(), current, presentationContext))
        {
            auto metrics = area;
            const float gap = 6.0f;
            const float width = (metrics.getWidth() - gap) * 0.5f;
            help::note (metrics.withWidth (juce::roundToInt (width)), help_text::integrated);
            help::note (metrics.withTrimmedLeft (juce::roundToInt (width + gap)), help_text::truePeak);
            reference_metric_painter::paintMetric (
                        g, metrics.removeFromLeft (juce::roundToInt (width)).toFloat(),
                        "INTEGRATED LOUDNESS", "LUFS", { current.aIntegratedLoudness, current.adjustedBIntegratedLoudness },
                        AWords::loudness, presentationContext, side);
            metrics.removeFromLeft (juce::roundToInt (gap));
            reference_metric_painter::paintMetric (
                        g, metrics.toFloat(), "MAXIMUM TRUE PEAK", "dBTP",
                        { current.aMaximumTruePeakDbtp, current.adjustedBMaximumTruePeakDbtp }, AWords::level,
                        presentationContext, side);
        }
        if (checkPage()) (void) paintCheckFooter (g, area);
    }
    else if (!comparisonView.isVisible())
    {
        if (presentationContext.referenceCheck && ! presentationContext.referenceCompact && ! current.viewBindings.empty()
            && current.viewBindings.front().startsWith ("spectrum_"))
            paintBandSummary (g, area.removeFromBottom (18), current, presentationContext);
        const int gap = 4;
        const auto width = presentationContext.referenceCheck ? (area.getWidth() - gap) * 56 / 100 : (area.getWidth() - gap) / 2;
        auto left = area.removeFromLeft (width);
        area.removeFromLeft (gap);
        reference_metric_painter::paintCompactDelta (
            g, left.toFloat(), "LUFS-I", { current.aIntegratedLoudness, current.adjustedBIntegratedLoudness }, "LU", AWords::loudness,
            presentationContext, side);
        reference_metric_painter::paintCompactDelta (
            g, area.toFloat(), "MAX TP", { current.aMaximumTruePeakDbtp, current.adjustedBMaximumTruePeakDbtp }, "dB", AWords::level,
            presentationContext, side);
    }
}
}
