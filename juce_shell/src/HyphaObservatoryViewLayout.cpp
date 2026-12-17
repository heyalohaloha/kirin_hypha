#include "HyphaObservatoryView.h"
#include "HyphaTextStyle.h"
#include "HyphaSurfacePresentation.h"
#include "HyphaMeasurePainter.h"
#include "HyphaFooterNoticeFont.h"
namespace hypha::observatory
{
namespace {
juce::Rectangle<int> toJuce (Rect r) { return { r.x, r.y, r.width, r.height }; }

// Folded, a page without the POST / Δ target (Reference) gives the target's place, and the gap
// before it, to the domain cycle: size, actions and guide move right by that much.
ShellLayout withoutFoldedTarget (ShellLayout layout)
{
    const auto shift = layout.observationTarget.x + layout.observationTarget.width
                     - (layout.sizeSelector.x + layout.sizeSelector.width);
    for (auto* rect : { &layout.sizeSelector, &layout.actions, &layout.guideRail, &layout.session })
        rect->x += shift;
    layout.domainNavigation.width += shift;
    layout.observationTarget.width = 0;
    return layout;
}
}
void View::resized()
{
    updateVuVisibility();
    levelHistoryArea = timeHistoryArea = {};
    statusStrip = {};
    statusStripOverBody = false;
    levelHistoryPointer.reset();
    hoveredLevelHistoryIndex.reset();
    const auto preset = currentPreset();
    const auto context = presentationContext();
    vuCalibrationControl.setPresentationContext (context);
    vuCalibrationControl.setVisible (hybridVuVisible());
    luFace.hideControls();
    for (auto* button : { &levelButton, &timeButton, &frequencyButton, &spaceButton, &measureButton, &measureAuto, &measureSound, &measureSignal,
                          &referenceButton, &domainCycleButton, &targetButton, &deltaButton,
                          &timeRangeButton, &timeRangeMenuButton, &compactLoudnessButton, &compactRangeButton,
                          &trackButton, &twoMixButton, &scaleButton, &sizeButton, &operationsButton,
                          &stopButton, &guideButton, &statusButton, &hybridVuButton,
                          &clearPeakClipButton, &resetButton, &noteButton, &captureButton,
                          &localBlindButton, &liveCompareButton, &candidateCompareButton, &livePreButton, &livePostButton,
                          &liveMatchButton, &liveEndButton, &liveReturnButton })
        button->setPresentationContext (context);
    auto layout = shellLayout (role, preset, guidePresence());
    if (footerFolds (preset.density) && layout.observationTarget.width > 0
        && selectedDomain == Domain::reference)
        layout = withoutFoldedTarget (layout);
    informationButton.setVisible (! captureFrame);
    informationButton.setBounds (toJuce (layout.roleTitle));
    sizeButton.setButtonText (preset.label);
    bodyArea = toJuce (layout.body);
    layoutLevelHistoryControls();
    connectionArea = toJuce (layout.connectionStatus);
    guideArea = toJuce (layout.guideRail);
    sessionArea = toJuce (layout.session);
    footerArea = toJuce (layout.footer);
    updateControls();
    if (hybridVuVisible())
    {
        bodyArea = getLocalBounds();
        layoutSignalActions (bodyArea, false);
        layoutMeasureAb (bodyArea, false);
        layoutMeasureFile (bodyArea, false);
        layoutPreTestSignal ({}, bodyArea);
        connectionArea = {};
        guideArea = {};
        sessionArea = {};
        footerArea = {};
        for (auto* button : { &levelButton, &timeButton, &frequencyButton, &spaceButton, &measureButton, &measureAuto, &measureSound, &measureSignal,
                              &referenceButton, &domainCycleButton, &targetButton, &deltaButton,
                              &timeRangeButton, &timeRangeMenuButton, &compactLoudnessButton, &compactRangeButton,
                              &trackButton, &twoMixButton, &scaleButton, &sizeButton, &operationsButton,
                              &stopButton, &guideButton, &statusButton, &resetButton,
                              &noteButton, &captureButton, &localBlindButton, &liveCompareButton, &candidateCompareButton,
                              &livePreButton, &livePostButton, &liveMatchButton, &liveEndButton,
                              &liveReturnButton })
            button->setVisible (false);
        const auto bounds = getLocalBounds();
        auto calibration = juce::Rectangle<int> (
            juce::roundToInt (bounds.getWidth() * 0.021f),
            juce::roundToInt (bounds.getHeight() * 0.880f),
            juce::roundToInt (bounds.getWidth() * 0.958f),
            juce::roundToInt (bounds.getHeight() * 0.095f));
        const auto buttonHeight = juce::jlimit (14, 30, calibration.getHeight() - 2);
        const auto vuWidth = juce::jlimit (42, 90,
                                           juce::roundToInt (bounds.getWidth() * 0.10f));
        const auto clearWidth = juce::jlimit (54, 112,
                                              juce::roundToInt (bounds.getWidth() * 0.14f));
        hybridVuButton.setVisible (true);
        hybridVuButton.setBounds (calibration.removeFromLeft (vuWidth)
                                      .withSizeKeepingCentre (vuWidth, buttonHeight));
        luFace.layout (calibration, buttonHeight, context); // LU and its window, only while Reference can be read
        clearPeakClipButton.setVisible (true);
        clearPeakClipButton.setBounds (calibration.removeFromRight (clearWidth)
                                          .withSizeKeepingCentre (clearWidth, buttonHeight));
        // POST must prompt for a song before reporting that a selected song's metric is unmeasured.
        const bool noPostSong = role == Role::post && luFace.facts().zero == lu_needle::Zero::noSong;
        const auto legendFont = labelFont (context, typography::TextRole::legend,
                                          typography::Composition::instrument);
        const auto legendWhole = juce::roundToInt (text_style::shownWidth (legendFont, vu_calibration::label (-20))) + 12;
        const bool vuFace = ! luFace.active() && ! metricFaceActive();
        // A notice keeps the room its shortest form needs; on the VU the calibration legend keeps its own.
        const auto notice = footer_notice_font::leastWidth (context, feedbackText);
        luFace.layoutReferenceStatus (calibration, buttonHeight, noPostSong ? std::nullopt : metricSelection.referenceReady(),
                                      juce::jmin (notice, calibration.getWidth() * 2 / 3) + (vuFace ? legendWhole + 8 : 0),
                                      metricSelection.referenceSong());
        // Keep the existing calibration centred beside the notice; its clickable text and the footer notice
        // each own a disjoint part of the same row. Neither paints over the VU or LR fields.
        const auto legendWidth = juce::jmin (calibration.getWidth(), legendWhole);
        auto legendArea = calibration;
        // Beside the song's plate the legend stands between the notice and the plate; without one it never moves.
        if (vuFace && luFace.referenceControl().isVisible() && notice > (calibration.getWidth() - legendWidth) / 2)
            legendArea = calibration.withTrimmedLeft (juce::jmin (notice, calibration.getWidth() - legendWidth));
        vuCalibrationControl.setBounds (legendArea.withSizeKeepingCentre (legendWidth, buttonHeight));
        // The LU face names its own 0 on the dial: the 0 VU legend gives its place to the notice line.
        vuCalibrationControl.setVisible (vuFace);
        sessionArea = (luFace.active() || metricFaceActive()) ? calibration : calibration.withRight (vuCalibrationControl.getX() - 6);
        statusStrip = sessionArea;
        statusButton.setBounds (sessionArea.withSizeKeepingCentre (sessionArea.getWidth(), buttonHeight));
        statusButton.setVisible (! captureFrame && feedbackText.isNotEmpty());
        if (onBodyLayoutChanged) onBodyLayoutChanged();
        return;
    }
    if (captureFrame)
        sessionArea.setRight (toJuce (layout.footer).getRight());
    const auto contract = presentationContract (preset);
    const auto compact = contract.family == ExperienceFamily::compactMeter;
    const auto singleDomainControl = ! contract.domainTabs;
    auto navigation = toJuce (layout.domainNavigation);
    // Folded footer: every status line (feedback, a running capture, WAITING and the like) goes to
    // the strip over the body's bottom edge; the cycle keeps its whole row.
    const bool folded = footerFolds (preset.density) && ! captureFrame;
    auto headerSlot = layout.contextSelector;
    const auto actionFont = labelFont (context, typography::TextRole::action);
    const auto labelWidth = [&] (const char* text)
    { return juce::roundToInt (std::ceil (text_style::shownWidth (actionFont, text))) + 8; };
    const auto trackWidth = labelWidth ("TRACK"), twoMixWidth = labelWidth ("2MIX");
    const auto referenceWidth = labelWidth ("REFERENCE");
    const int headerGap = preset.density == Density::compact ? 1 : 4;
    if (! captureFrame)
    {
        const auto titleFont = labelFont (context, typography::TextRole::shellTitle);
        const auto titleStyle = typography::resolve (context, typography::TextRole::shellTitle);
        const auto titleMinimum = 12 + text_style::requiredWidth (
            titleFont, role == Role::post ? "POST" : "PRE", titleStyle)
            + (preset.density == Density::compact ? 3 : 5)
            + juce::roundToInt (std::ceil (text_style::shownWidth (titleFont, "HYPHA")));
        const auto needed = std::max (0, trackWidth + twoMixWidth + referenceWidth + 2 * headerGap - headerSlot.width);
        // Borrow only unused title pixels. Its glyph positions, font and connection slot stay fixed.
        const auto reclaimed = std::min (needed, std::max (0, layout.roleTitle.width - titleMinimum));
        informationButton.setBounds (toJuce (layout.roleTitle).withTrimmedRight (reclaimed));
        headerSlot.x -= reclaimed;
        headerSlot.width += reclaimed;
    }
    const auto headerSelectors = surface_presentation::headerSelectors (
        headerSlot, preset.density, trackWidth, twoMixWidth, referenceWidth);
    const auto preSignalInHeader = layoutPreTestSignal (toJuce (headerSlot), bodyArea);
    trackButton.setVisible (! preSignalInHeader && ! captureFrame);
    twoMixButton.setVisible (! preSignalInHeader && ! captureFrame);
    trackButton.setBounds (toJuce (headerSelectors[0]).reduced (1, 2));
    twoMixButton.setBounds (toJuce (headerSelectors[1]).reduced (1, 2));
    referenceButton.setVisible (! preSignalInHeader && ! captureFrame && ! measurementOnlySurround);
    referenceButton.setBounds (toJuce (headerSelectors[2]).reduced (1, 2));
    referenceButton.setButtonText (text_style::shownWidth (actionFont, "REFERENCE")
        <= referenceButton.getWidth() - 6 ? "REFERENCE" : "REF");
    domainCycleButton.setVisible (singleDomainControl);
    levelButton.setVisible (! singleDomainControl);
    timeButton.setVisible (! singleDomainControl);
    frequencyButton.setVisible (! measurementOnlySurround && ! singleDomainControl);
    unavailable::set (frequencyButton, domainCapabilities (role).frequency, "Available in POST");
    spaceButton.setVisible (! measurementOnlySurround && ! singleDomainControl);
    const auto measureAvailable = role == Role::post && ! measurementOnlySurround;
    measureButton.setVisible (measureAvailable && ! singleDomainControl);
    measure_face::layoutControls (bodyArea, measureAvailable && selectedDomain == Domain::measure && ! recordDisplayShowing(),
                                  measureAuto, measureSound, measureSignal);
    layoutSignalActions (bodyArea, measureAvailable);
    layoutMeasureAb (bodyArea, measureAvailable && ! recordDisplayShowing());
    layoutMeasureFile (bodyArea, measureAvailable);
    if (singleDomainControl)
        domainCycleButton.setBounds (navigation);
    else
    {
        auto remaining = navigation;
        const auto domainCount = measurementOnlySurround ? 2 : (measureAvailable ? 5 : 4);
        const auto width = remaining.getWidth() / domainCount;
        levelButton.setBounds (remaining.removeFromLeft (width));
        timeButton.setBounds (measurementOnlySurround ? remaining
                                                      : remaining.removeFromLeft (width));
        if (! measurementOnlySurround)
            frequencyButton.setBounds (remaining.removeFromLeft (width));
        if (! measurementOnlySurround)
            spaceButton.setBounds (remaining.removeFromLeft (width));
        if (measureAvailable) measureButton.setBounds (remaining);
    }

    const bool splitTargets = role == Role::post
                           && isFullDensity (preset.density);
    const bool reference = selectedDomain == Domain::reference || selectedDomain == Domain::measure;
    targetButton.setVisible (role == Role::post && ! reference);
    deltaButton.setVisible (splitTargets && ! reference && capabilities().targetSelectable);
    auto targetArea = toJuce (layout.observationTarget);
    if (deltaButton.isVisible())
    {
        const auto width = (targetArea.getWidth() - 4) / 2;
        targetButton.setBounds (targetArea.removeFromLeft (width).reduced (0, 2));
        targetArea.removeFromLeft (4);
        deltaButton.setBounds (targetArea.withWidth (width).reduced (0, 2));
    }
    else
        targetButton.setBounds (targetArea.reduced (0, 2));
    timeRangeButton.setVisible (capabilities().historyRange && timeControlsShown());
    timeRangeMenuButton.setVisible (timeRangeButton.isVisible() && isFullDensity (preset.density));
    scaleButton.setVisible (capabilities().loudnessScale && timeControlsShown());
    if (scaleButton.isVisible())
    {
        const auto density = preset.density;
        auto available = bodyArea; auto controls = available.removeFromTop (timeNavigationHeight (density));
        scaleButton.setBounds (
            controls.removeFromRight (timeScaleWidth (density)).reduced (2, 2));
    }
    if (timeRangeButton.isVisible())
    {
        const auto density = preset.density;
        auto available = bodyArea; auto controls = available.removeFromTop (timeNavigationHeight (density));
        if (scaleButton.isVisible()) controls.removeFromRight (timeScaleWidth (density));
        auto range = controls.removeFromRight (juce::jmax (120, timeRangeWidth (density)));
        if (timeRangeMenuButton.isVisible())
            timeRangeMenuButton.setBounds (range.removeFromRight (28).reduced (2, 2));
        timeRangeButton.setBounds (range.reduced (2, 2));
    }
    const bool compactLevel = compact && selectedDomain == Domain::level;
    compactLoudnessButton.setVisible (false);
    // 100% is view-only: CURRENT / MAX is chosen at 125% and above.
    compactRangeButton.setVisible (compactLevel && preset.density != Density::compact
                                   && target() == ObservationTarget::absolute);
    if (compactLevel)
    {
        auto compactBody = bodyArea;
        auto compactControls = compactBody.removeFromTop (20);
        if (compactRangeButton.isVisible())
            compactRangeButton.setBounds (
                compactControls.removeFromRight (
                    juce::jmin (74, compactControls.getWidth())).reduced (2, 1));
    }
    sizeButton.setVisible (! captureFrame);
    if (! captureFrame)
        sizeButton.setBounds (toJuce (layout.sizeSelector).reduced (1, 2));
    guideButton.setVisible (guidePresence() == GuidePresence::present);
    guideButton.setBounds (guideArea.reduced (1, 2));
    auto footerActions = toJuce (layout.actions);
    if (reference && isFullDensity (preset.density))
    {
        footerActions.setLeft (footerActions.getRight() - (preset.density == Density::inspection ? 290 : 250));
        sessionArea.setRight (footerActions.getX() - 4);
    }
    if (! captureFrame && (liveCompareState.active || liveCompareState.postHeldTenthsDb < 0))
    {
        // Safety controls own the compact second row while comparing. The rise must never be
        // reduced to an invisible tooltip to preserve unrelated navigation in this narrow rail.
        if (folded)
        {
            footerActions.setX (layout.header.x);
            footerActions.setWidth (layout.header.width);
            for (auto* button : { &domainCycleButton, &targetButton, &deltaButton, &sizeButton, &guideButton })
                button->setVisible (false);
        }
        else
        {
            int minimum = footerButtonWidth ("RETURN +24.0 dB")
                        + footerButtonWidth ("POST") + footerButtonWidth ("MENU");
            if (reference && liveCompareState.active && liveCompareState.blindAvailable)
            {
                // The longer label must not push the live Blind entry out of the Reference rail.
                const int comparison = footerButtonWidth ("PRE WAIT") + footerButtonWidth ("POST -24.0 dB")
                    + footerButtonWidth ("MATCH") + footerButtonWidth ("LIVE BLIND")
                    + footerButtonWidth ("END +24.0 dB") + footerButtonWidth ("MENU");
                const int available = footerActions.getRight() - footerArea.getX() - 48;
                minimum = juce::jmax (minimum, juce::jmin (comparison, available));
            }
            footerActions.setLeft (std::min (footerActions.getX(), footerActions.getRight() - minimum));
            sessionArea.setRight (footerActions.getX() - 4);
        }
    }
    // Every footer notice owns enough room for its localized text, including direct action
    // failures and notices after END. Host/reason allowlists miss existing and future sentences.
    // Keep all action slots, and reserve a full-width row only when the rail cannot fit it.
    if (!captureFrame && !folded && feedbackText.isNotEmpty())
    {
        const auto font = feedbackText == "Cannot write to folder. Check access."
                       || feedbackText == "2MIX has no DRUM; showing TIME / HISTORY"
                       || feedbackText == live_compare_ui::keepTailEndedNotice
                       || feedbackText == record_ui::wavWaiting
                       || feedbackText == live_compare_ui::preProcessingNotice
                       || feedbackText.startsWith ("Waiting up to 10 s, then ")
                       || feedbackText == comparison_ui::beforeRealtimeBounce || feedbackText == comparison_ui::endThenRetry
            ? footer_notice_font::fontForText (context, feedbackText, sessionArea.getWidth())
            : monoFont (context, typography::TextRole::legend);
        const int reservedChain = chainReadoutText.isEmpty() ? 0 : juce::roundToInt (text_style::shownWidth (
            monoFont (context, typography::TextRole::action), "LOAD 100%/100%")) + 12;
        if (text_style::shownWidth (font, feedbackText) > sessionArea.getWidth() - reservedChain - 8)
        {
            const auto width = footerArea.getWidth() - reservedChain - 8;
            const auto rowHeight = juce::jmax (statusStripHeight() + 4,
                footer_notice_font::wrappedHeight (context, feedbackText, width) + 6);
            sessionArea = footerArea.withY (footerArea.getY() - rowHeight).withHeight (rowHeight);
            footerArea.setTop (sessionArea.getY());
            bodyArea.setBottom (bodyArea.getBottom() - rowHeight);
        }
    }
    // The chain timing the user keeps in the footer keeps its place at the rail's right end, wide
    // enough for its shortest form in the footer buttons' size (the larger of the rail's two sizes);
    // paintFooter draws the longest form that fits there.
    const auto chainMinimum = juce::roundToInt (text_style::shownWidth (
        monoFont (presentationContext(), typography::TextRole::action), "LOAD 100%/100%")) + 12;
    const auto chainRoom = ! captureFrame && ! folded && chainReadoutText.isNotEmpty()
        && sessionArea.getWidth() >= chainMinimum + 48 ? chainMinimum : 0;
    // Status keeps the rail when it fits; the details action and tooltip retain the same text.
    statusStripOverBody = folded;
    statusStrip = folded ? bodyArea.withTop (bodyArea.getBottom() - statusStripHeight()) : sessionArea;
    statusButton.setVisible (! captureFrame && ! folded && feedbackText.isNotEmpty());
    statusButton.setBounds (sessionArea.reduced (1, 2).withTrimmedRight (chainRoom));
    layoutFooterActions (footerActions);
    if (onBodyLayoutChanged) onBodyLayoutChanged();
}
}
