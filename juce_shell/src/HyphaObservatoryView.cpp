#include "HyphaObservatoryView.h"
#include "HyphaHybridVuPainter.h"
#include "HyphaSpacePainter.h"
#include "HyphaTimeHistoryPainter.h"
#include "HyphaObservationEquality.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"
#include "HyphaLanguage.h"
#include <utility>
namespace hypha::observatory
{
namespace
{
juce::Rectangle<int> toJuce (Rect value)
{
    return { value.x, value.y, value.width, value.height };
}
const char* domainName (Domain domain)
{
    switch (domain)
    {
        case Domain::level:     return "LEVEL";
        case Domain::time:      return "TIME";
        case Domain::frequency: return "FREQ";
        case Domain::space:     return "SPACE";
        case Domain::reference: return "REF";
        case Domain::measure:   return "MEASURE";
    }
    return "LEVEL";
}
void drawPanel (juce::Graphics& g, juce::Rectangle<int> area,
                ExperienceFamily family, float corner = 4.0f)
{
    const auto opacity = family == ExperienceFamily::compactMeter ? 0.96f : 0.76f;
    surface_material::paintPanel (g, area.toFloat(), opacity, corner);
}
#include "HyphaObservatoryViewButtonStyle.h"

}
View::View (Role roleIn, std::shared_ptr<const metric_face::MetricChassisPair> candidateChassis,
            metric_face::Selection::ChassisProvider chassisProvider) : role (roleIn)
{
    metricSelection.candidateChassis = std::move (candidateChassis);
    metricSelection.chassisProvider = chassisProvider;
    setOpaque (true);
    setMouseClickGrabsKeyboardFocus (false);
    initializeLevelHistoryControls(); initializeVuCalibrationControl();
    addAndMakeVisible (informationButton);
    informationButton.setExplicitFocusOrder (1);
    informationButton.onClick = [this] { if (onInformation) onInformation(); };
    for (auto* button : { &levelButton, &timeButton, &frequencyButton, &spaceButton, &measureButton,
                          &referenceButton,
                          &domainCycleButton, &targetButton, &deltaButton, &timeRangeButton, &timeRangeMenuButton,
                          &compactLoudnessButton, &compactRangeButton,
                          &trackButton, &twoMixButton, &scaleButton, &sizeButton, &operationsButton,
                          &stopButton, &guideButton, &statusButton, &hybridVuButton,
                          &clearPeakClipButton, &resetButton, &captureButton })
    {
        styleButton (*button);
        addAndMakeVisible (*button);
    }
    levelButton.onClick = [this] { if (onDomainChange) onDomainChange (Domain::level); };
    timeButton.onClick = [this] { if (onDomainChange) onDomainChange (Domain::time); };
    frequencyButton.onClick = [this] { if (onDomainChange) onDomainChange (Domain::frequency); };
    spaceButton.onClick = [this] { if (onDomainChange) onDomainChange (Domain::space); };
    measureButton.onClick = [this] { if (onDomainChange) onDomainChange (Domain::measure); };
    measureButton.setComponentID ("observatory-measure");
    attachMeasureControls();
    configureHeaderSelectors();
    int focusOrder = 2;
    for (auto* button : { &trackButton, &twoMixButton, &referenceButton, &levelButton, &timeButton,
                          &frequencyButton, &spaceButton, &measureButton, &domainCycleButton, &targetButton, &deltaButton })
        button->setExplicitFocusOrder (focusOrder++);
    referenceButton.setComponentID ("observatory-reference");
    levelButton.setComponentID ("observatory-level"); timeButton.setComponentID ("observatory-time");
    frequencyButton.setComponentID ("observatory-frequency"); spaceButton.setComponentID ("observatory-space");
    targetButton.setComponentID ("observatory-target"); deltaButton.setComponentID ("observatory-delta");
    resetButton.setComponentID ("observatory-reset"); domainCycleButton.setComponentID ("observatory-domain-cycle");
    setReferenceOwned (false);
    domainCycleButton.onClick = [this]
    { if (onDomainMenu) onDomainMenu(); else cycleDomain(); };
    targetButton.onClick = [this]
    {
        if (isFullDensity (currentPreset().density))
        {
            if (onTargetChange) onTargetChange (ObservationTarget::absolute);
            return;
        }
        const auto next = selectedTarget == ObservationTarget::absolute
            ? ObservationTarget::delta : ObservationTarget::absolute;
        if (onTargetChange) onTargetChange (next);
    };
    deltaButton.onClick = [this]
    {
        if (onTargetChange) onTargetChange (ObservationTarget::delta);
    };
    timeRangeButton.onClick = [this] { cycleTimeRange(); };
    timeRangeMenuButton.setComponentID ("observatory-time-range-menu");
    timeRangeMenuButton.setTitle ("Choose history time range");
    timeRangeMenuButton.setTooltip ("Choose history time range");
    timeRangeMenuButton.onClick = [this] { if (onTimeRangeMenu) onTimeRangeMenu(); };
    compactLoudnessButton.onClick = [this]
    {
        const auto next = ! selectedShortTermLoudness;
        if (onLoudnessChange) onLoudnessChange (next); else setShortTermLoudness (next);
    };
    compactRangeButton.onClick = [this] { setCompactMaximum (! compactShowsMaximum); };
    scaleButton.onClick = [this]
    {
        const auto next = meter_context::nextScale (selectedScaleMode);
        if (onScaleChange) onScaleChange (next); else setScaleMode (next);
    };
    compactLoudnessButton.setTooltip ("Switch loudness: M (400 ms) / S (3 s)"); compactRangeButton.setTooltip ("Switch current / session maximum values");
    scaleButton.setTooltip ("Switch WIDE / FOCUS loudness scale");
    sizeButton.onClick = [this] { if (onSizeMenu) onSizeMenu(); else cycleSize(); };
    sizeButton.setTooltip ("Choose an exact editor size");
    operationsButton.setTooltip ("Measurement and display controls");
    operationsButton.setComponentID ("observatory-menu");
    operationsButton.onClick = [this] { if (onOperationsMenu) onOperationsMenu(); };
    stopButton.setColour (juce::TextButton::textColourOffId, COL_FLORA_BR);
    stopButton.setComponentID ("observatory-stop");
    stopButton.setTooltip ("Stop the selected PRE / POST Record");
    stopButton.onClick = [this] { if (onStop) onStop(); };
    guideButton.setColour (juce::TextButton::textColourOffId, COL_GUIDE_BR);
    guideButton.setTooltip ("Open the received Kirin OS Guide details");
    guideButton.onClick = [this] { if (onGuideDetails) onGuideDetails(); };
    statusButton.setColour (juce::TextButton::textColourOffId, COL_NORMAL);
    statusButton.onClick = [this] { if (onFeedbackDetails) onFeedbackDetails(); };
    hybridVuButton.setComponentID ("observatory-hybrid-vu");
    hybridVuButton.setTitle ("Hybrid VU");
    hybridVuButton.setDescription (i18n::tr ("Show or hide VU. Needles: left and right, or one in mono. Bars: True Peak. Numbers update about twice per second."));
    hybridVuButton.setTooltip (i18n::tr ("Show or hide VU. Needles: L/R. Bars: True Peak.")); // one line in the footer; the description has it all
    hybridVuButton.onClick = [this] { requestHybridVuToggle(); };
    clearPeakClipButton.setComponentID ("observatory-clear-peak-clip");
    clearPeakClipButton.setTitle ("Clear True Peak and Clip holds");
    clearPeakClipButton.setDescription (
        "Clear held channel True Peak and Clip indicators; keep current values and history");
    clearPeakClipButton.setTooltip ("Clear peak/clip holds only; history stays");
    clearPeakClipButton.onClick = [this]
    {
        if (onClearPeakClipHolds) onClearPeakClipHolds();
    };
    resetButton.onClick = [this] { if (onReset) onReset(); };
    noteButton.setComponentID ("observatory-note"); addChildComponent (noteButton); // identity only
    captureButton.setComponentID ("observatory-capture");
    captureButton.onClick = [this] { if (onCapture) onCapture(); };
    configureComparisonEntries();
    updateControls();
}
void View::setDomain (Domain value)
{
    value = sanitizeDomain (role, value);
    if (measurementOnlySurround
        && value != Domain::level && value != Domain::time)
        value = Domain::level;
    if (selectedDomain == value) return;
    if (selectedDomain == Domain::measure) leaveMeasurePresentation();
    retireTimePresentation (true);
    invalidateSessionPresentation();
    selectedDomain = value;
    if (value != Domain::reference) lastMeasurementDomain = value;
    levelInspection.clear();
    levelHistoryPointer.reset();
    hoveredLevelHistoryIndex.reset();
    levelHistoryArea = timeHistoryArea = {};
    updateControls();
    resized();
    repaint();
}
void View::setTimeRange (TimeRange value)
{
    if (timeRange == value)
        return;
    retireTimePresentation (true);
    invalidateSessionPresentation();
    timeRange = value;
    history.clear();
    clearRunSummary();
    levelHistoryPointer.reset();
    hoveredLevelHistoryIndex.reset();
    updateControls();
    repaint (bodyArea);
}
void View::setTarget (ObservationTarget value)
{
    if (! targetAllowed (role, value) || selectedTarget == value) return;
    levelSplit.finishDrag();
    timePresentation.selectMainTarget (static_cast<std::uint8_t> (value == ObservationTarget::delta ? KIRIN_TIME_DELTA
        : role == Role::pre ? KIRIN_TIME_PRE : KIRIN_TIME_POST));
    invalidateSessionPresentation();
    selectedTarget = value;
    levelInspection.clear();
    history.clear();
    clearRunSummary();
    levelHistoryPointer.reset();
    hoveredLevelHistoryIndex.reset();
    updateControls();
    resized();
    repaint();
}
void View::setDeltaTargetEnabled (bool enabled)
{
    if (deltaTargetEnabled == enabled)
        return;
    deltaTargetEnabled = enabled;
    updateControls();
}
void View::setConnection (juce::String text, juce::Colour colour, ConnectionState state)
{
    if (connectionText == text && connectionColour == colour && connectionState == state)
        return;
    connectionText = std::move (text);
    connectionColour = colour;
    connectionState = state;
    repaint();
}

void View::setExternalConnectionLabelVisible (bool visible)
{
    if (externalConnectionLabelVisible == visible)
        return;
    externalConnectionLabelVisible = visible;
    repaint (connectionArea);
}

bool View::setWatchDisplay (const KirinWatchDisplay& display, bool available)
{
    if (watchDisplayAvailable == available && observation_equality::same (watchDisplay, display))
        return false;
    watchDisplay = display;
    watchDisplayAvailable = available;
    const bool visible = selectedDomain == Domain::level || hybridVuVisible();
    if (visible) repaint (bodyArea);
    return visible;
}

void View::setShortTermLoudness (bool shortTerm)
{
    if (selectedShortTermLoudness == shortTerm)
        return;
    selectedShortTermLoudness = shortTerm;
    updateControls();
    repaint (bodyArea);
}

void View::setCompactMaximum (bool maximum)
{
    if (compactShowsMaximum == maximum)
        return;
    compactShowsMaximum = maximum;
    updateControls();
    repaint (bodyArea);
}

void View::setGuide (juce::String primary, juce::String detail, bool emphasized)
{
    if (guidePrimary == primary && guideDetail == detail && guideEmphasized == emphasized)
        return;
    const bool changedPresence = (guidePrimary.isNotEmpty() || guideDetail.isNotEmpty())
        != (primary.isNotEmpty() || detail.isNotEmpty());
    guidePrimary = std::move (primary);
    guideDetail = std::move (detail);
    guideEmphasized = emphasized;
    updateControls();
    if (changedPresence)
        resized();
    repaint();
}

void View::clearGuide()
{
    if (guidePrimary.isEmpty() && guideDetail.isEmpty())
        return;
    guidePrimary.clear();
    guideDetail.clear();
    guideEmphasized = false;
    updateControls();
    resized();
    repaint();
}

void View::setHistory (std::vector<KirinMeterHistoryEntry> entries)
{
    if (! entries.empty()) observeLatestHistoryEntry (entries.back());
    if (history.size() == entries.size()
        && std::equal (history.begin(), history.end(), entries.begin(),
                       [] (const auto& a, const auto& b) { return observation_equality::same (a, b); }))
        return;
    history = std::move (entries); runHistoryRevision.reset();
    runSummary = target() == ObservationTarget::absolute
        ? run_summary::summarize (history) : run_summary::Result {};
    refreshLevelHistoryHover();
    updateLevelHistoryControls();
    if (selectedDomain == Domain::time
        || (selectedDomain == Domain::level && fullCockpit()))
        repaint (bodyArea);
}

View::HistoryRequest View::historyRequest() const noexcept
{
    const auto maxOutput = static_cast<size_t> (juce::jlimit (
        128, 1'200, juce::jmax (1, bodyArea.getWidth()) * 2));
    switch (timeRange)
    {
        case TimeRange::seconds30: return { KIRIN_METER_HISTORY_10_HZ, 300, maxOutput, "30 s" };
        case TimeRange::minutes2:  return { KIRIN_METER_HISTORY_10_HZ, 1'200, maxOutput, "2 MIN" };
        case TimeRange::minutes10: return { KIRIN_METER_HISTORY_10_HZ, 6'000, maxOutput, "10 MIN" };
        case TimeRange::hours2:    return { KIRIN_METER_HISTORY_1_HZ, 7'200, maxOutput, "2 H" };
        case TimeRange::hours24:   return { KIRIN_METER_HISTORY_0_1_HZ, 8'640, maxOutput, "24 H" };
    }
    return {};
}

GuidePresence View::guidePresence() const noexcept
{
    return (guidePrimary.isNotEmpty() || guideDetail.isNotEmpty())
        ? GuidePresence::present : GuidePresence::absent;
}

void View::cycleDomain()
{
    const auto next = measurementOnlySurround
        ? (selectedDomain == Domain::level ? Domain::time : Domain::level)
        : nextDomain (role, selectedDomain);
    if (onDomainChange) onDomainChange (next);
}

void View::cycleTimeRange()
{
    invalidateSessionPresentation();
    timeRange = timeRange == TimeRange::seconds30 ? TimeRange::minutes2
              : timeRange == TimeRange::minutes2 ? TimeRange::minutes10
              : timeRange == TimeRange::minutes10 ? TimeRange::hours2
              : timeRange == TimeRange::hours2 ? TimeRange::hours24 : TimeRange::seconds30;
    if (onTimeRangeChange)
        onTimeRangeChange (timeRange);
    updateControls();
    history.clear();
    clearRunSummary();
    repaint (bodyArea);
}

void View::updateControls()
{
    spaceLive.setPresented (selectedDomain == Domain::space && ! hybridVuVisible()
                            && ! captureFrame && ! measurementOnlySurround);
    levelButton.setToggleState (selectedDomain == Domain::level, juce::dontSendNotification);
    timeButton.setToggleState (selectedDomain == Domain::time, juce::dontSendNotification);
    frequencyButton.setToggleState (selectedDomain == Domain::frequency, juce::dontSendNotification);
    spaceButton.setToggleState (selectedDomain == Domain::space, juce::dontSendNotification);
    referenceButton.setToggleState (selectedDomain == Domain::reference, juce::dontSendNotification);
    measureButton.setToggleState (selectedDomain == Domain::measure, juce::dontSendNotification);
    domainCycleButton.setToggleState (true, juce::dontSendNotification);
    domainCycleButton.setButtonText (domainName (selectedDomain));
    const bool fullCockpit = isFullDensity (currentPreset().density);
    targetButton.setButtonText (
        fullCockpit ? "POST"
                    : target() == ObservationTarget::absolute ? "POST" : hypha::delta());
    targetButton.setToggleState (
        fullCockpit ? target() == ObservationTarget::absolute
                    : target() == ObservationTarget::delta,
        juce::dontSendNotification);
    if (! capabilities().targetSelectable)
        targetButton.setButtonText (target() == ObservationTarget::absolute ? "POST" : hypha::delta());
    // Greyed, a click says why: the page has a fixed target, or Delta needs one channel (M/S has none).
    const juce::String targetReason = ! capabilities().targetSelectable ? juce::String (capabilities().help)
                                                                       : juce::String ("Select LR, MID, or SIDE to view Delta");
    unavailable::set (targetButton, capabilities().targetSelectable && (fullCockpit || deltaTargetEnabled), targetReason);
    targetButton.setTooltip (deltaTargetEnabled ? capabilities().help
                                                : "Select LR, MID, or SIDE to view Delta");
    deltaButton.setToggleState (target() == ObservationTarget::delta,
                                juce::dontSendNotification);
    unavailable::set (deltaButton, capabilities().targetSelectable && deltaTargetEnabled, targetReason);
    deltaButton.setTooltip (deltaTargetEnabled
        ? "POST minus PRE; select POST to return to absolute values"
        : "Select LR, MID, or SIDE to view Delta");
    timeRangeButton.setButtonText (historyRequest().label);
    compactLoudnessButton.setButtonText (
        selectedShortTermLoudness ? "LOUDNESS S" : "LOUDNESS M");
    compactLoudnessButton.setToggleState (true, juce::dontSendNotification);
    compactRangeButton.setButtonText (compactShowsMaximum ? "MAX" : "CURRENT");
    compactRangeButton.setToggleState (true, juce::dontSendNotification);
    trackButton.setToggleState (selectedDomain != Domain::reference
        && selectedMeterContext == meter_context::MeterContext::trackStem, juce::dontSendNotification);
    twoMixButton.setToggleState (selectedDomain != Domain::reference
        && selectedMeterContext == meter_context::MeterContext::twoMix, juce::dontSendNotification);
    scaleButton.setButtonText (
        selectedScaleMode == meter_context::ScaleMode::wide ? "WIDE" : "FOCUS");
    scaleButton.setToggleState (true, juce::dontSendNotification);
    sizeButton.setButtonText (
        displayedEditorWidth > 0 ? displayedSizeLabel : currentPreset().label);
    const auto guideLabel = guidePrimary.containsIgnoreCase ("MASKING") ? "MASKING"
                          : guidePrimary.containsIgnoreCase ("INSPECT") ? "INSPECT"
                          : guidePrimary.containsIgnoreCase ("CONNECT") ? "CONNECT"
                                                                       : "OS GUIDE";
    guideButton.setButtonText (guideLabel);
    guideButton.setToggleState (guideEmphasized, juce::dontSendNotification);
    guideButton.setTooltip ((guidePrimary + "  " + guideDetail).trim());
    statusButton.setButtonText (feedbackText);
    refreshFeedbackLanguage();
    hybridVuButton.setToggleState (hybridVuVisible(), juce::dontSendNotification);
}


juce::Rectangle<int> View::spaceTraceBounds() const
{
    if (bodyArea.isEmpty() || selectedDomain != Domain::space) return {};
    return space_field::plotBounds (bodyArea,
        presentation().family == ExperienceFamily::compactMeter, presentationContext()).expanded (2);
}

void View::paint (juce::Graphics& g)
{
    metricHelpCount = 0;
    readoutReasons.clear();
    const key_light::Scope light (*this);
    if (hybridVuVisible())
    {
        paintHybridVu (g); paintLiveNow (g, liveNowArea, liveCompareState, presentationContext());
        return;
    }
    const auto state = worldState();
    const auto contract = presentation();
    if (contract.worldBackdrop)
        background.draw (g, getLocalBounds(), state);
    else
    {
        g.setColour (BG);
        g.fillRect (getLocalBounds());
    }
    const auto layout = shellLayout (role, currentPreset(), guidePresence());
    if (contract.domainWorld)
    {
        background.drawDomainBed (g, bodyArea, state);
        if (selectedDomain == Domain::time)
            background.drawHyphaSpecimen (g, bodyArea, state);
    }
    paintHeader (g, layout);
    if (recordDisplayShowing())
        paintRecordDisplay (g, bodyArea);
    else if (selectedDomain == Domain::level && (captureFrame || fullCockpit()))
        paintLevelWithHistory (g, bodyArea);
    else if (selectedDomain == Domain::level) paintLevel (g, levelMeterBounds());
    else if (selectedDomain == Domain::time && ! externalAnalysisBodyActive)
        paintTime (g, bodyArea);
    else if (selectedDomain == Domain::measure)
        paintMeasureBody (g, bodyArea);
    else if (selectedDomain == Domain::space)
        space_field::paint (g, bodyArea, observatoryFrame.meter, monoSumHistory,
                            currentFactsAvailable(), frameAvailable,
                            contract.family == ExperienceFamily::compactMeter,
                            presentationContext(), spaceLive.attached() ? &spaceLive : nullptr);
    else drawPanel (g, bodyArea, contract.family);
    paintFooter (g, layout);
    paintLiveNow (g, liveNowArea, liveCompareState, presentationContext(), livePreButton.isVisible() && livePostButton.isVisible() ? livePreButton.getBounds().getUnion (livePostButton.getBounds()) : juce::Rectangle<int>());
    observatory_world::paintPlateFrame (g, getLocalBounds(), state);
}

void View::paintHeader (juce::Graphics& g, const ShellLayout& layout)
{
    const auto contract = presentation();
    drawPanel (g, toJuce (layout.header), contract.family, 5.0f);
    const auto state = worldState();
    auto statusArea = toJuce (layout.connectionStatus);
    if (contract.hyphaAperture)
        observatory_world::paintHyphaAperture (g, statusArea, state, connectionColour);
    else
        observatory_world::paintPairRoot (g, statusArea, state, connectionColour);
    const auto density = currentPreset().density;
    const auto context = presentationContext();
    auto titleArea = toJuce (layout.roleTitle).reduced (6, 0);
    const auto roleText = role == Role::post ? juce::String ("POST") : juce::String ("PRE");
    const auto roleFont = labelFont (context, typography::TextRole::shellTitle);
    const auto roleWidth = juce::jmin (
        titleArea.getWidth() - 20,
        text_style::requiredWidth (roleFont, roleText,
                                  typography::resolve (context, typography::TextRole::shellTitle)));
    auto roleArea = titleArea.removeFromLeft (juce::jmax (1, roleWidth));
    titleArea.removeFromLeft (density == Density::compact ? 3 : 5);
    g.setFont (labelFont (context, typography::TextRole::shellTitle));
    g.setColour (role == Role::post ? COL_FLORA : COL_LED_BLUE);
    text_style::draw (g, roleText, roleArea, context, typography::TextRole::shellTitle,
                      juce::Justification::centredLeft);
    g.setColour (COL_NORMAL);
    g.setFont (labelFont (context, typography::TextRole::shellTitle));
    text_style::draw (g, "HYPHA",
                      titleArea.translated (0, density == Density::compact ? 1 : 0), context,
                      typography::TextRole::shellTitle, juce::Justification::centredLeft);
    if (! externalConnectionLabelVisible || captureFrame)
    {
        g.setColour (connectionColour);
        g.setFont (monoFont (context, typography::TextRole::status));
        if (contract.hyphaAperture)
            statusArea.removeFromLeft (22);
        text_style::drawText (g, connectionText, statusArea.reduced (4, 0),
                    juce::Justification::centredRight);
    }
}

}
