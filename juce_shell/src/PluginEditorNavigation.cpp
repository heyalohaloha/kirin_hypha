#include "PluginEditor.h"
#include "HyphaSpectrumUiContract.h"

#include <algorithm>

void KirinHyphaEditor::configureNavigationActions()
{
    observatoryView.onDomainChange = [this] (auto domain) { requestObservatoryDomain (domain); };
    observatoryView.onTargetChange = [this] (auto target) { requestObservationTarget (target); };
    configureShortcuts();
}

void KirinHyphaEditor::requestObservatoryDomain (hypha::observatory::Domain domain)
{
    if (refusedByBlind()) return;
    if (! isPost && (domain == hypha::observatory::Domain::frequency
                     || domain == hypha::observatory::Domain::reference
                     || domain == hypha::observatory::Domain::measure))
    {
        showRefusal ("Available in POST");
        return;
    }
    if (processorRef.surroundMeasurementOnly() && domain != hypha::observatory::Domain::level
        && domain != hypha::observatory::Domain::time)
    {
        showRefusal ("This view uses mono or stereo. In the DAW, insert Hypha on a track with the same mono or stereo input and output.");
        return;
    }
    clearWatchTransient (true);
    if (observatoryView.dismissHybridVuForCurrentRecording()) resized();
    setObservatoryDomain (domain);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (observatoryDomain == hypha::observatory::Domain::time)
        processorRef.setTimePagePreference (analysisPage);
   #endif
    publishUserWatchView();
}

void KirinHyphaEditor::requestObservationTarget (hypha::observatory::ObservationTarget target)
{
    if (refusedByBlind()) return;
    if (! observatoryView.capabilities().targetSelectable) return;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (target == hypha::observatory::ObservationTarget::delta
        && hypha::ui_contract::deltaBlockedByMidSide (
            observatoryDomain == hypha::observatory::Domain::frequency,
            spectrumView.isPsbObservation(), spectrumView.isMidSideObservation()))
    {
        showActionRefusal ("Select LR, MID, or SIDE to view Delta");
        return;
    }
   #endif
    clearWatchTransient (true);
    nextTimeSnapshotMs = 0.0;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    clearAnalysisOwnerLabel();
    attackView.retireV2();
    nextDrumSummaryMs = 0.0;
   #endif
    observatoryView.setTarget (target);
    processorRef.setObservatoryTargetPreference (hypha::observatory::stateValue (target));
    if (target == hypha::observatory::ObservationTarget::delta)
    {
        comparisonActionAwaitingResult = true;
        comparisonActionAfterGeneration = comparisonObservedGeneration > 0
            ? comparisonObservedGeneration - 1 : 0;
    }
    else comparisonActionAwaitingResult = false; // a Delta answer is not said over an absolute view
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    spectrumView.setAbsoluteObservation (
        target == hypha::observatory::ObservationTarget::absolute);
    if (analysisPage == AnalysisPage::spectrum) configureSpectrumAnalysis();
   #endif
    publishUserWatchView();
}

#if ! KIRIN_HYPHA_PRE_DISPLAY
void KirinHyphaEditor::requestTimePage (AnalysisPage page)
{
    if (refusedByBlind() || observatoryDomain != hypha::observatory::Domain::time) return;
    clearWatchTransient (true);
    if (observatoryDomain != hypha::observatory::Domain::time) setObservatoryDomain (hypha::observatory::Domain::time);
    setAnalysisPage (page);
    processorRef.setTimePagePreference (analysisPage);
    publishUserWatchView();
}

// Cycle only the TIME pages exposed in this release.
void KirinHyphaEditor::stepTimePage (int direction)
{
    requestTimePage (hypha::analysis_navigation::stepPublicTimePage (analysisPage, direction,
        hypha::meter_context::drumAttackAvailable (processorRef.meterContextPreference())));
}
#endif

void KirinHyphaEditor::setObservatoryDomain (hypha::observatory::Domain domain)
{
    tooltip.hideTip();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (localBlindOpen || liveBlindOpen) return;
   #endif
    const auto role = isPost ? hypha::observatory::Role::post : hypha::observatory::Role::pre;
    domain = hypha::observatory::sanitizeDomain (role, domain);
    if (processorRef.surroundMeasurementOnly()
        && domain != hypha::observatory::Domain::level
        && domain != hypha::observatory::Domain::time)
        domain = hypha::observatory::Domain::level;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (observatoryDomain == hypha::observatory::Domain::reference
        && domain != hypha::observatory::Domain::reference)
    {
        if (processorRef.referenceAuditionSnapshot().blindPhase == hypha::reference_audition::BlindPhase::inactive)
            processorRef.selectReferenceA (false); // Leaving REF retires V/C/B only, not APP.
        else
            processorRef.endReferenceBlind (displayedBlindId);
        referenceRematchUntil = 0.0;
        dropReferenceAfterTail();  // leaving REF drops a V, C or B press waiting for the A/B tail
    }
   #endif
    if (domain != hypha::observatory::Domain::measure && measureFileRequest != 0)
        cancelMeasureResultFile();
    watchTransient.ownsLocalTime = false;
    observatoryDomain = domain;
    processorRef.setObservatoryDomainPreference (hypha::observatory::stateValue (domain));
    observatoryView.setDomain (domain);
#if ! KIRIN_HYPHA_PRE_DISPLAY
    if (domain != hypha::observatory::Domain::frequency)
        observatoryView.setDeltaTargetEnabled (true);
    spectrumView.setAbsoluteObservation (
        observatoryView.target() == hypha::observatory::ObservationTarget::absolute);
    const auto page = domain == hypha::observatory::Domain::frequency
        ? AnalysisPage::spectrum : AnalysisPage::meters;
    setAnalysisPage (page);
    updateTimePageNavigation();
#endif
    resized();
    repaint();
}
