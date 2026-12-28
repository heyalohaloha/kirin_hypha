#include "HyphaObservatoryView.h"
#include "HyphaRecordBindingNotice.h"

namespace hypha::observatory
{
void View::setFoldedLevelNoticeHeight (int height)
{
    if (foldedLevelNoticeHeight == height) return;
    foldedLevelNoticeHeight = height;
    if (selectedDomain == Domain::level && ! recordDisplayShowing()) repaint (bodyArea);
}
juce::Rectangle<int> View::levelMeterBounds() const noexcept
{
    return captureFrame ? bodyArea
        : bodyArea.withTrimmedBottom (juce::jlimit (0, bodyArea.getHeight(), foldedLevelNoticeHeight));
}
void View::configureHeaderSelectors()
{
    trackButton.setComponentID ("observatory-meter-context-track");
    twoMixButton.setComponentID ("observatory-meter-context-2mix");
    trackButton.onClick = [this] { chooseMeterContext (meter_context::MeterContext::trackStem); };
    twoMixButton.onClick = [this] { chooseMeterContext (meter_context::MeterContext::twoMix); };
    referenceButton.onClick = [this]
    {
        if (selectedDomain != Domain::reference && onDomainChange) onDomainChange (Domain::reference);
    };
}

void View::chooseMeterContext (meter_context::MeterContext context)
{
    if (selectedMeterContext == context && selectedDomain != Domain::reference) return;
    if (onContextChange) onContextChange (context); else setMeterContext (context);
    if (selectedDomain == Domain::reference && onDomainChange) onDomainChange (lastMeasurementDomain);
}

void View::initializeVuCalibrationControl()
{
    addChildComponent (vuCalibrationControl);
    vuCalibrationControl.onClick = [this] { if (onVuCalibrationMenu) onVuCalibrationMenu(); };
    luFace.onLayoutChange = [this] { updateVuVisibility(); resized(); repaint(); };
}

void View::setVuCalibration (int value, bool choiceAvailable)
{
    const auto previous = vuCalibrationControl.referenceDbfs();
    vuCalibrationControl.setReference (value);
    // The preference belongs to this track's identity, which is still being resolved.
    unavailable::set (vuCalibrationControl, choiceAvailable, "VU calibration: connecting; try again in a moment");
    if (hybridVuVisible() && previous != vuCalibrationControl.referenceDbfs()) repaint();
}

void View::setAnalysisPage (analysis_navigation::Page page)
{
    if (analysisPage == page) return;
    retireTimePresentation (true);
    invalidateSessionPresentation();
    analysisPage = page;
    history.clear(); clearRunSummary();
    updateControls(); resized(); repaint();
}

void View::setAttackPaired (bool paired)
{
    if (attackPaired == paired) return;
    attackPaired = paired;
    updateControls(); repaint();
}

void View::setCompactReferenceNotices (bool enabled)
{
    if (compactReferenceNotices == enabled) return;
    compactReferenceNotices = enabled;
    setFeedback (rawFeedbackText);
    resized();
}

void View::setFeedback (juce::String text)
{
    rawFeedbackText = text;
    if (compactReferenceNotices && text == record_ui::wavWaiting) text.clear();
    if (compactReferenceNotices && text.isEmpty() && footerStatusNeedsAction()) text = footerStatusText();
    if (feedbackText == text) return;
    const auto previousBody = bodyArea;
    feedbackText = std::move (text);
    refreshFeedbackLanguage();
    updateControls();
    resized();
    if (hybridVuVisible() || bodyArea != previousBody) repaint(); else repaint (sessionArea);
}

void View::refreshFeedbackLanguage()
{
    const auto vuHelp = i18n::tr ("Show or hide VU. Needles: left and right, or one in mono. Bars: True Peak. Numbers update about twice per second.");
    if (hybridVuButton.getDescription() != vuHelp)
    { hybridVuButton.setDescription (vuHelp); hybridVuButton.setTooltip (i18n::tr ("Show or hide VU. Needles: L/R. Bars: True Peak.")); }
    const auto visibleText = i18n::tr (feedbackText);
    setTooltip (visibleText);
    setDescription (visibleText);
    statusButton.setTooltip (visibleText);
    statusButton.setTitle (visibleText);
    // Native hover help must follow the current language, just as the status label does.
    levelButton.setTooltip (i18n::tr ("Show loudness and peaks"));
    timeButton.setTooltip (i18n::tr ("Show changes over time"));
    frequencyButton.setTooltip (i18n::tr ("Show frequencies"));
    spaceButton.setTooltip (i18n::tr ("Show stereo balance and width"));
    measureButton.setTooltip (i18n::tr ("Open measurement views"));
    domainCycleButton.setTooltip (i18n::tr ("Choose a meter page"));
    timeRangeButton.setTooltip (i18n::tr ("Cycle history time range"));
    previousPeakButton.setTooltip (i18n::tr (juce::String::fromUTF8 (u8"Hold the previous true-peak event above −1 dBTP; measurement continues")));
    nextPeakButton.setTooltip (i18n::tr (juce::String::fromUTF8 (u8"Hold the next true-peak event above −1 dBTP; measurement continues")));
    historyLiveButton.setTooltip (i18n::tr ("Resume scrolling history; measurement and maximum values stay unchanged"));
    historyCopyButton.setTooltip (i18n::tr ("Copy the end time of the measured interval (host clock, not always project time)"));
}

bool View::setHostRecording (bool recording)
{
    if (hostRecording == recording)
        return false;
    hostRecording = recording;
    hybridVuDismissedForCurrentRecording = false;
    updateControls();
    resized();
    repaint();
    // The view changed by itself: say why (MENU > Hybrid VU during DAW recording turns it off), and
    // withdraw it when recording ends.
    if (onAutomaticNotice) onAutomaticNotice ("DAW recording: showing Hybrid VU", recordingHybridVuRequested());
    return true;
}

bool View::setHybridVuOnRecordEnabled (bool enabled)
{
    if (hybridVuOnRecordEnabled == enabled)
        return false;
    hybridVuOnRecordEnabled = enabled;
    updateControls();
    resized();
    repaint();
    return true;
}

bool View::dismissHybridVuForCurrentRecording()
{
    if (! hostRecording || ! hybridVuOnRecordEnabled
        || hybridVuDismissedForCurrentRecording)
        return false;
    hybridVuDismissedForCurrentRecording = true;
    updateControls();
    resized();
    repaint();
    return true;
}

bool View::setManualHybridVuVisible (bool visible)
{
    if (manualHybridVuSelected == visible)
        return false;
    manualHybridVuSelected = visible;
    updateControls();
    resized();
    repaint();
    return true;
}

void View::setSurroundMeasurementOnly (bool enabled)
{
    if (measurementOnlySurround == enabled)
        return;
    levelSplit.finishDrag();
    measurementOnlySurround = enabled;
    if (enabled)
    {
        manualHybridVuSelected = false;
        if (selectedDomain != Domain::level && selectedDomain != Domain::time)
            selectedDomain = Domain::level;
    }
    updateControls();
    resized();
    repaint();
}

void View::requestHybridVuToggle()
{
    if (hybridVuVisible())
    {
        manualHybridVuSelected = false;
        if (recordingHybridVuRequested())
            hybridVuDismissedForCurrentRecording = true;
    }
    else
        manualHybridVuSelected = true;
    updateControls();
    resized();
    repaint();
    if (onHybridVuChange) onHybridVuChange (hybridVuVisible());
}

int View::timeControlsHeight() const noexcept
{
    if (selectedDomain != Domain::time) return 0;
    const bool controls = (capabilities().historyRange || capabilities().loudnessScale)
                       && currentPreset().density != Density::compact;
    return (role == Role::post || controls) ? timeNavigationHeight (currentPreset().density) : 0;
}
void View::setMeterContext (meter_context::MeterContext value)
{
    if (selectedMeterContext == value)
        return;
    selectedMeterContext = value;
    resized();
    repaint();
}

void View::setScaleMode (meter_context::ScaleMode value)
{
    if (selectedScaleMode == value)
        return;
    selectedScaleMode = value;
    updateControls();
    repaint (bodyArea);
}

void View::setExternalAnalysisBodyActive (bool active)
{
    if (externalAnalysisBodyActive == active)
        return;
    externalAnalysisBodyActive = active;
    repaint (bodyArea);
}

void View::setRunSummaryMode (bool active)
{
    if (showRunSummary == active)
        return;
    showRunSummary = active;
    runHistoryRevision.reset(); // One fresh typed read on return; keep the last accepted display.
    repaint (bodyArea);
}

void View::adoptRunHistory (std::uint64_t revision, const std::vector<KirinTimeHistoryEntryV2>& rows)
{
    if (runHistoryRevision == revision) return;
    runSummary = target() == ObservationTarget::absolute ? run_summary::summarizeTyped (rows) : run_summary::Result {};
    runHistoryRevision = revision;
    if (showRunSummary) repaint (bodyArea);
}

juce::Rectangle<int> View::analysisBodyBounds() const noexcept
{
    auto area = bodyArea;
    if (selectedDomain == Domain::time)
        area.removeFromTop (timeControlsHeight());
    // Reference keeps its bottom actions clear; FREQ keeps its bottom axis labels clear.
    // Both pages end where the folded status strip begins; the FREQ graph keeps its size, so a passing
    // two-line notice lies over its lower edge instead of moving it.
    if (statusStripOverBody && (selectedDomain == Domain::reference || selectedDomain == Domain::frequency)
        && ! (compactReferenceNotices && feedbackText.isEmpty()))
        area.setBottom (selectedDomain == Domain::reference ? statusStrip.getY()
                                                            : statusStrip.getBottom() - statusStripHeight (false));
    return area;
}

juce::Rectangle<int> View::timeNavigationBounds() const noexcept
{
    if (selectedDomain != Domain::time)
        return {};
    const auto density = currentPreset().density;
    auto available = bodyArea;
    auto row = available.removeFromTop (timeNavigationHeight (density));
    if (capabilities().loudnessScale && timeControlsShown())
        row.removeFromRight (timeScaleWidth (density));
    if (capabilities().historyRange && timeControlsShown())
        row.removeFromRight (juce::jmax (120, timeRangeWidth (density)));
    return row;
}
}
