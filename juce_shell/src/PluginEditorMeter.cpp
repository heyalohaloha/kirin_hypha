#include "PluginEditor.h"
#include "HyphaFaultTriggers.h"
#include "HyphaChainTimingPreference.h"
#include "HyphaChainTimingText.h"
#include "HyphaRecordBindingNotice.h"

void KirinHyphaEditor::refreshWatchSnapshot()
{
    observatoryView.setLevelNumericInterval (processorRef.displaySettings.get().numericMs());
    KirinWatchDisplay watch {};
    if (! processorRef.pollWatchDisplay (watch))
        return;
    observatoryWatchDisplay = watch;
    haveObservatoryWatchDisplay = true;
}

uint8_t KirinHyphaEditor::refreshRecordPhase()
{
    const auto ticket = processorRef.restoreOrPairTicket();
    KirinRecordDisplay observed {};
    const bool fresh = processorRef.pollRecordDisplay (observed);
    if (fresh)
    {
        cachedRecordDisplay = observed;
        haveRecordDisplay = true;
    }
    const auto phase = haveRecordDisplay ? cachedRecordDisplay.phase
                                         : (uint8_t) KIRIN_RECORD_DISPLAY_WATCH;
    auto visible = cachedRecordDisplay;
    // A previous snapshot can still provide absolute values, not current-pair attribution.
    if (! fresh || ! hypha::live_compare::Authority::sameSettledTicket (ticket, processorRef.restoreOrPairTicket()))
        visible.pair_matches_current = 0;
    observatoryView.setRecordDisplay (
        visible,
        haveRecordDisplay && phase != KIRIN_RECORD_DISPLAY_WATCH);
    return phase;
}

void KirinHyphaEditor::updatePre()
{
    const bool alive = processorRef.measureAlive();
    const int signal = processorRef.signalStateLive();
    const bool recording = processorRef.isRecording();
    const bool acknowledged = processorRef.recordAcknowledged();
    const bool preset = processorRef.presetAvailable();

    nameField.setModelName (processorRef.preName());
    nameField.setFallback (instanceId8());

    const double now = nowSecs();
    if (acknowledged && ! prevAck)
        bannerUntil = now + 3.0;
    prevAck = acknowledged;

    const auto recordPhase = refreshRecordPhase();
    refreshWatchSnapshot();

    const auto anomaly = processorRef.pathAnomalyMessage();
    if (anomaly.isNotEmpty())
    {
        if (anomaly.startsWith ("invalid-path:") || anomaly.startsWith ("invalid-identity:"))
        {
            feedbackStrip.faults.report (hypha::fault::Id::restore, now);
            pathAnomalyText.clear();
        }
        else pathAnomalyText = anomaly;
        pathAnomalyUntil = now + 5.0;
    }
    const bool anomalyActive = now < pathAnomalyUntil && pathAnomalyText.isNotEmpty();
    const auto recordError = processorRef.recordErrorMessage();
    const juce::String status = anomalyActive ? pathAnomalyText
                              : recordError.isNotEmpty() ? recordError
                              : recordPhase == KIRIN_RECORD_DISPLAY_UNAVAILABLE
                                  ? juce::String ("Final measurement unavailable")
                              : hypha::signal_product::peerBridgeMismatch()
                                  ? juce::String ("Reopen DAW: PRE/POST version mismatch")
                                  : juce::String();
    observeFaults (status);
    updateFeedback (now, recording && recordPhase != KIRIN_RECORD_DISPLAY_FINALIZING && now < bannerUntil, status);
    led.setState (hypha::deriveLedState (
        alive, signal, recording, acknowledged, preset));
}

void KirinHyphaEditor::updatePost()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (localBlindOpen || liveBlindOpen)
        return;
   #endif
    const bool alive = processorRef.measureAlive();
    const int signal = processorRef.signalStateLive();
    const bool recording = processorRef.isRecording();
    const bool acknowledged = processorRef.recordAcknowledged();
    const bool preset = processorRef.presetAvailable();
    observatoryView.setNoteAvailability (processorRef.licenseIsOs(), recording);
    observatoryView.setRecordActive (recording);
    nameField.setModelName (processorRef.pairDisplayName());
    const auto badge = hypha::pair_labels::connectedBadge (badgeNames, processorRef, nowSecs());
    nameField.setDisplayName (badge.isNotEmpty() ? badge : processorRef.livePairHeadingName(), badgeNames.numberedDetail());
    // The same lock as the PRE menu: a connected pair is not changed during playback.
    nameField.setEditingEnabled (! (processorRef.isPlaying() && processorRef.heartbeatLive()
                                    && processorRef.pairStatus() != KIRIN_PAIR_STATUS_UNPAIRED));

    const double now = nowSecs();
    if (acknowledged && ! prevAck)
        bannerUntil = now + 3.0;
    prevAck = acknowledged;

    const auto recordPhase = refreshRecordPhase();
    const auto anomaly = processorRef.pathAnomalyMessage();
    if (anomaly.isNotEmpty())
    {
        if (anomaly.startsWith ("invalid-path:") || anomaly.startsWith ("invalid-identity:"))
        {
            feedbackStrip.faults.report (hypha::fault::Id::restore, now);
            pathAnomalyText.clear();
        }
        else pathAnomalyText = anomaly;
        pathAnomalyUntil = now + 5.0;
    }
    const bool anomalyActive = now < pathAnomalyUntil && pathAnomalyText.isNotEmpty();

    // Kept by the processor until a refusal on the status line has been read.
    const auto pairNotice = refusalOnStatus() ? juce::String() : processorRef.drainPairActionNotice();
    if (pairNotice.isNotEmpty())
    {
        automaticPairNotice = false;
        comparisonNoticeReason = KIRIN_COMPARISON_REASON_NONE;
        namedMatchToastScope = {};
        toastText = pairNotice;
        feedbackStrip.faults.report (hypha::fault::fromNotice (pairNotice), now);
        toastUntil = now + 3.0;
    }

    // The chain timing on the footer, only while the user keeps it turned on (INV-LC25).
    const auto chain = hypha::ChainTimingFooterPreference::shared().isEnabled()
        ? hypha::chain_timing::footerReadout (processorRef.chainTimingView())
        : hypha::chain_timing::FooterReadout {};
    if (chainFooterCadence.show (now, processorRef.restoreOrPairTicket(), chain.text.isNotEmpty(),
                                chain.text.isNotEmpty() && chain.text != "CHAIN LOAD --", chain.caution))
    {
        chainFooterText = chain.text;
        observatoryView.setChainReadout (chain.text, chain.caution);
    }

    const auto recordError = processorRef.recordErrorMessage();
    const auto liveWarning = liveCompareWarningText();
    bool recordWavPending = false;
    const bool recordWavKnown = ! recording && processorRef.pollRecordWavBindingWaiting (recordWavPending);
    const bool recordWavBindingWaiting = recordWavBinding.observe (now, recording, recordWavKnown, recordWavPending);
    const juce::String status = anomalyActive ? pathAnomalyText
                              : recordError.isNotEmpty() ? recordError
                              : recordPhase == KIRIN_RECORD_DISPLAY_UNAVAILABLE
                                  ? juce::String ("Final measurement unavailable")
                              : liveWarning.isNotEmpty() ? liveWarning
                              : recordWavBindingWaiting ? juce::String (hypha::record_ui::wavWaiting)
                              : juce::String();
    observeFaults (status);
    updateFeedback (now, recording && recordPhase != KIRIN_RECORD_DISPLAY_FINALIZING && now < bannerUntil, status);

    refreshWatchSnapshot();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (refreshAnalysisViews (
            alive, signal, recording, acknowledged, preset,
            processorRef.pairStatus()))
        return;
   #endif

    led.setState (hypha::deriveLedState (
        alive, signal, recording, acknowledged, preset));
}

// The pair a waiting press belongs to, with the processor's restore and pair ticket: a preset or Undo restore,
// or unpairing and pairing again, drops the press even when the PRE id and name come back the same.
juce::String KirinHyphaEditor::waitingPairKey() const
{
    return processorRef.pairedPreInstanceId() + "|" + processorRef.pairDisplayName() + "|"
         + juce::String ((juce::int64) processorRef.restoreOrPairTicket());
}

void KirinHyphaEditor::dropWaitingRequests()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    liveCompareStartAfterReturnUntil = 0.0;
    afterTail = {};
    referenceRematchUntil = 0.0;
   #endif
}
