#include "PluginEditor.h"
#include "EditorPresentationPoll.h"
#include "PluginEditorLu.h"
#include "HyphaMeterMaterialPreference.h"
#include "HyphaLocalBlindUiContract.h"
#include "measure/SoundHero.h"
#include "HyphaLanguage.h"
#include "HyphaMeasureLive.h"
#include "HyphaSessionPresentation.h"
#include "HyphaDisplayNumber.h"
KirinHyphaEditor::~KirinHyphaEditor()
{
    observatoryView.levelSplit.finishDrag();
    hypha::owned_popup::registry().removeEditor (*this);
   #if ! defined (KIRIN_HYPHA_U07Q)
    processorRef.setStoppedAuMeasurePreparationVisible (stoppedAuMeasurePreparationLease, false);
   #endif
    processorRef.setReferenceMetricObservationEnabled (false);
    processorRef.setPreSharpObservationEnabled (false);
    stopTimer();
    cancelMeasureResultFile();
    publishWatchWindow (false);
    processorRef.stageReferenceCompareWatch (nullptr, nullptr, this);
    processorRef.stageReferenceSeriesWatch (nullptr, nullptr, this);
    removeMouseListener (&unavailableClicks);
    processorRef.vuLive().setEnabled (false);
    setConstrainer (nullptr); // the size rule is a member and goes before the base editor
    pairPreview.reset();
    processorRef.cancelReferenceMediaReattach (this);
    processorRef.setReferenceViewPresented (false, this);
    releaseAppearanceVisibility();
    commitEditorSizeStateIfSettled (true);
    tooltip.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
    if (isPost)
    {
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        matchChoicePopup.close();
        if (localBlindOpen) processorRef.cancelLocalBlindProductSession();
        // LISTEN and live BLIND belong to the processor; closing its window is not END. AUTO rests
        // with the processor and a window of the same LISTEN continues it (INV-LC16). The rest is
        // keyed to the LISTEN and the restore and pair ticket: a loop wrap or a playback gap keeps it.
        processorRef.liveCompareAutoRest() = { liveCompareAuto.on, liveCompareAuto.approvedPreDb,
            liveCompareAuto.ceilingDbtp, processorRef.liveCompareListenSession(), processorRef.restoreOrPairTicket(),
            liveCompareAuto.peakDbtp, liveCompareAuto.matchKnown };
       #endif
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        processorRef.endReferenceBlind (displayedBlindId);
       #endif
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        attackView.retireV2();
        processorRef.endAnalysisUiSession (analysisOwnerToken);
        analysisOwnerToken = 0;
       #endif
    }
}
void KirinHyphaEditor::refreshMeasureSound (const KirinObservatoryFrame* frame, int pairStatus)
{
    // The open SOUND list keeps its reading while the processor can still save it.
    if (const auto held = observatoryView.heldSoundResult();
        held != 0 && processorRef.measureFilePresentation() == held) return;
    KirinMeasureSoundView sound {};
    bool accepted = false;
    const auto isolated = processorRef.candidateMeasurementIsolated();
    const bool parameterBypassed = processorRef.vst3ParameterBypassed();
    const bool finish = frame && frame->version == KIRIN_OBSERVATORY_FRAME_VERSION
        && ! parameterBypassed && ! isolated && pairStatus == KIRIN_PAIR_STATUS_PAIRED
        && frame->signal_state == KIRIN_SIGNAL_STATE_ACTIVE && ! frame->meter_stalled
        && frame->meter.state == KIRIN_METER_SESSION_ACTIVE && frame->meter.channels == 2
        && frame->comparison_reason != KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH
        && frame->comparison_reason != KIRIN_COMPARISON_REASON_AUDITION_ACTIVE
        && frame->comparison_reason != KIRIN_COMPARISON_REASON_PRE_BYPASSED
        && frame->comparison_reason != KIRIN_COMPARISON_REASON_PRE_INACTIVE;
    using namespace hypha::analysis_presentation;
    const auto stamp = processorRef.analysisPresentationSource();
    std::uint8_t state = KIRIN_MEASURE_SOUND_UNAVAILABLE;
    const auto status = processorRef.pollMeasureSoundTyped (sound, finish, accepted, state);
    const bool playing = processorRef.isPlaying() && processorRef.heartbeatLive();
    const auto sameStamp = stamp.same (processorRef.analysisPresentationSource());
    const bool sameRun = frame && hypha::session_presentation::sameIdentity (soundPresentationMeter, frame->meter)
        && soundPresentationBinding == frame->comparison_identity
        && soundPresentationBindingGeneration == frame->comparison_generation;
    soundPresentationBusy = status == Status::busy;
    if (!finish || !playing || !sameRun || !sameStamp) soundPresentationGate.clear();
    if (soundPresentationBusy)
    {
        const auto retain = soundPresentationGate.observe (stamp, Status::busy, finish && playing && sameRun && sameStamp,
            juce::Time::getMillisecondCounterHiRes(), 1);
        // Draw only the prior accepted SOUND reading; its Save offer cannot be reused.
        observatoryView.setMeasureFilePresentation (0);
        if (retain == Decision::held) return;
    }
    if (status != Status::ready) { accepted = false; state = KIRIN_MEASURE_SOUND_UNAVAILABLE; sound = {}; }
    // POST keeps its last LUFS-M through a pause; after a resume it is shown only once the current
    // run has a completed observation, even if MEASURE was not open across the stop (Astra 12-13 A-3).
    const bool localFresh = frame == nullptr || frame->version != KIRIN_OBSERVATORY_FRAME_VERSION
        || frame->signal_state != KIRIN_SIGNAL_STATE_ACTIVE || frame->meter.state != KIRIN_METER_SESSION_ACTIVE
        || frame->meter.reserved[0] != 0;
    const auto auCycle = playing && hypha::live_compare::isAuCycle (processorRef.analysisPairingLoopBlock());
    const auto reading = hypha::measure_face::live (frame, isolated, pairStatus, state, sound, playing,
                                                    localFresh, auCycle, parameterBypassed);
    const auto token = processorRef.measureFilePresentation();
    if (parameterBypassed || isolated || pairStatus != KIRIN_PAIR_STATUS_PAIRED || token == 0
        || (frame && (frame->signal_state == KIRIN_SIGNAL_STATE_BYPASSED
            || frame->comparison_reason == KIRIN_COMPARISON_REASON_AUDITION_ACTIVE)))
        observatoryView.invalidateFinishedSound();
    else if (playing)
        observatoryView.resumeSound();
    juce::String summary;
    if (reading.paired)
    {
        if (frame && sameStamp && finish && playing && status == Status::ready)
        {
            soundLastPresentedSource = stamp;
            soundPresentationMeter = frame->meter;
            soundPresentationBinding = frame->comparison_identity;
            soundPresentationBindingGeneration = frame->comparison_generation;
            soundPresentationGate.observe (stamp, Status::ready, true, juce::Time::getMillisecondCounterHiRes(), 1);
        }
        const auto& point = sound.points[sound.count - 1];
        summary = hypha::measure_face::sound_hero::pairSummary (point.pre_lufs_m, point.post_lufs_m, point.delta_lu);
        observatoryView.setMeasureFilePresentation (accepted ? token : 0);
        if (frame && accepted && token != 0)
            observatoryView.rememberSoundResult (token, summary, processorRef.measureResultTime (token), frame->meter, sound);
    }
    else
    {
        soundPresentationGate.clear();
        const bool stopped = ! parameterBypassed && frame && frame->version == KIRIN_OBSERVATORY_FRAME_VERSION
            && ! playing && frame->signal_state == KIRIN_SIGNAL_STATE_INACTIVE
            && frame->comparison_reason != KIRIN_COMPARISON_REASON_AUDITION_ACTIVE
            && ! isolated && pairStatus == KIRIN_PAIR_STATUS_PAIRED;
        if (stopped && observatoryView.showFinishedSound (token, frame->meter)) return;
        observatoryView.setMeasureFilePresentation (0);
        sound = {};
        if (reading.local) summary = "POST " + hypha::display_number::fixed (frame->meter.lufs_m, 1) + " LUFS-M";
    }
    observatoryView.setMeasureSound (sound, reading.hint, summary);
}
void KirinHyphaEditor::setEditorPresentationRate (int hz)
{
    editorPresentationHz = hz;
    syncEditorPresentationCadence (isVisible() && (getPeer() == nullptr || isShowing()));
}
void KirinHyphaEditor::syncEditorPresentationCadence (bool showing)
{
    if (! showing) feedbackStrip.faults.current (nowSecs(), false);
    const auto wanted = hypha::editor_presentation::intervalMs (showing, editorPresentationHz);
    if (wanted > 0 && getTimerInterval() != wanted) startTimer (wanted);
}
void KirinHyphaEditor::timerCallback()
{
    tooltip.retireOutsideEditor();
    observatoryView.levelSplit.checkDragCapture();
    reportPreferenceWrites();
    if (! isShowing()) hypha::owned_popup::registry().clearWindows (*this);
    // Native embedded-window restoration need not send a JUCE visibility event. This timer
    // survives a hidden SPACE frame timer and resumes it on the first showing editor tick.
    observatoryView.refreshSpaceVisibility();
    serviceMeasureFileWrite();
    // Some DAWs retain a hidden editor. UI acquisition belongs only to a showing editor;
    // processor Meter Session and independent workers continue without editor presentation.
    // A visible detached editor is also used by native hosts/tests before its peer is attached.
    // Once attached, ancestor visibility and minimisation are part of the showing contract.
    const auto showing = isVisible() && (getPeer() == nullptr || isShowing());
    syncEditorPresentationCadence (showing);
   #if ! defined (KIRIN_HYPHA_U07Q)
    processorRef.setStoppedAuMeasurePreparationVisible (stoppedAuMeasurePreparationLease,
        showing && isPost && ! informationBlockedByBlind()
        && (observatoryView.autoPresented() || observatoryView.measureResponsePresented()));
   #endif
   #if defined (KIRIN_HYPHA_U07Q)
    if (showing && qualificationControls.getParentComponent() == nullptr)
    {
        qualificationControls.bind (isPost, [this] (int item)
        {
            if (isVisible() && (getPeer() == nullptr || isShowing()) && ! informationBlockedByBlind())
                showActionNotice (processorRef.qualification.action (processorRef, item));
        });
        addChildComponent (qualificationControls);
        resizeGrip.toFront (false);
    }
    qualificationControls.setVisible (showing && ! informationBlockedByBlind());
   #endif
    if (!showing)
    {
       #if (JUCE_WINDOWS || JUCE_MAC) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
        referenceAppEntry.retireWaitPresentation();
       #endif
        // A retained editor keeps its explicitly chosen local TIME width while hidden.
        retireHiddenWatchView (false);
        if (meterResetDialog != nullptr)
        {
            meterResetDialog->exitModalState (0);
            meterResetDialog.reset();
        }
        closeMeasureBackupDialog(); infoDialog.reset();
        pairPreview.reset();
        pairPreviewShown = {};
        pairPreviewPressed = {};
        pairPreviewObservedGeneration = 0;
        processorRef.cancelReferenceMediaReattach (this);
        processorRef.setReferenceViewPresented (false, this);
        processorRef.vuLive().setEnabled (false);
        processorRef.setPreSharpObservationEnabled (false);
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        // AUTO rests while hidden: nothing below runs, so it neither measures nor moves (INV-LC16).
        matchChoicePopup.close();
        // A LISTEN or MATCH press that has not started yet is dropped, never run later.
        dropWaitingRequests();
        syncAnalysisDemand();
       #endif
        observatoryView.syncProductPanel (false);
        observatoryView.setPreTestSignal (0, {}, {});
        observatoryView.setSignalControls (0, false);
        observatoryView.invalidateFinishedSound();
        observatoryView.setMeasureSound ({}, {}, {});
        observatoryView.clearMeasureAbPresentation();
        observatoryView.setMeasureFilePresentation (0);
        if (measureFileRequest != 0) cancelMeasureResultFile();
        measureSavedNotice.clear();
       #if ! KIRIN_HYPHA_PRE_DISPLAY && ! defined (KIRIN_HYPHA_U07Q)
        hideHistoricalCopyView();
       #endif
        return;
    }
    if (! isPost)
    {
        const auto pre = processorRef.signalPreReadout();
        juce::String title;
        if (pre.generation != 0)
        {
            title = hypha::i18n::tr ("TEST SIGNAL");
            if (pre.peak > 0.f)
                title += "  " + juce::String (20.0 * std::log10 (pre.peak), 1) + " dBFS";
        }
        observatoryView.setPreTestSignal (pre.generation, title, hypha::i18n::tr ("Stop test signal"));
    }
    const bool measureShown = observatoryView.measurePanelVisible();
    if (measureShown) observatoryView.restoreMeasureMode (processorRef.measureModePreference());
    if (measureShown) observatoryView.restoreAutoPlan (processorRef.autoPlanPreference());
    const bool measureMayDisclose = measureShown && ! informationBlockedByBlind();
    observatoryView.setMeasureDisclosureBlocked (measureShown && ! measureMayDisclose);
    layoutMeasureSavedNotice();
    observatoryView.syncProductPanel (measureMayDisclose);
    if (measureMayDisclose && isPost)
        observatoryView.setMeasurePath (processorRef.heartbeatLive(), processorRef.isPlaying(),
                                       processorRef.pairStatus() == KIRIN_PAIR_STATUS_PAIRED);
    const auto filePresentation = measureMayDisclose && observatoryView.measureFilePresented()
        ? processorRef.measureFilePresentation() : 0;
    // SOUND must present a token together with its matching numbers, never on its own.
    if (! observatoryView.measureLiveSelected() || filePresentation == 0)
        observatoryView.setMeasureFilePresentation (filePresentation);
    observatoryView.setSavedAutoFilePresentation (processorRef.savedAutoFileFor (filePresentation));
    observatoryView.refreshOpenResultSheet();
    const auto currentResult = observatoryView.acceptsMeasureFilePresentation (filePresentation);
    if (measureFileRequest != 0 && (! currentResult || measureFileChosenPresentation != filePresentation))
    {
        cancelMeasureResultFile();
        if (measureMayDisclose) showActionRefusal ("Not saved: the display changed. Save again.");
    }
    // Explanation only. The processor remains the sole admission authority.
    const auto signalBlock = [&] () -> juce::String {
        if (! isPost) return "BLOCKED POST";
        const auto mode = processorRef.measureModePreference();
        if (mode != 0u && mode != 2u) return "BLOCKED MODE";
        if (const auto* transition = processorRef.signalProductTransientBlock()) return transition;
        if (! processorRef.signalUserGeneration())
        {
           #if ! defined (KIRIN_HYPHA_U07Q)
            return processorRef.stoppedMeasurePreparationFeedback();
           #else
            return "BLOCKED ADMISSION";
           #endif
        }
       #if defined (KIRIN_HYPHA_U07Q)
        if (! processorRef.qualification.ready()) return "BLOCKED ADMISSION";
        if ((processorRef.outputStates() & ~hypha::output_owner::bit (hypha::output_owner::State::signalMeasure)) != 0)
            return "BLOCKED OUTPUT";
       #else
        if (processorRef.outputStates() != 0) return hypha::output_owner::outputBlockCode (processorRef.outputStates());
        const auto latest = processorRef.stoppedMeasurePreparationFeedback();
        if (hypha::measure_face::MeasureLayout::preferObservedAaxBlock (latest)) return latest;
       #endif
        return "BLOCKED CONTROL";
    };
    if (measureMayDisclose && observatoryView.measureResponsePresented())
    {
        const auto generation = processorRef.signalUserGeneration();
        const bool ready = generation != 0 && processorRef.signalUserCanStart();
        const auto blocked = ready ? juce::String() : measurePreGuide.explain (processorRef, signalBlock());
        observatoryView.setSignalControls (generation, ready, blocked, ! ready && processorRef.stoppedFamilyMissingForCopy(), processorRef.signalUserActionId());
        juce::String status;
        switch (processorRef.measureViewState())
        {
            case KIRIN_MEASURE_VIEW_PENDING:   status = "RESULT PENDING"; break;
            case KIRIN_MEASURE_VIEW_STOPPING:  status = "STOP PENDING"; break;
            case KIRIN_MEASURE_VIEW_CANCELLED: status = "CANCELLED"; break;
            case KIRIN_MEASURE_VIEW_FAILED:    status = "Check the signal path and try again"; break;
            case KIRIN_MEASURE_VIEW_PARTIAL:
            case KIRIN_MEASURE_VIEW_READY:
                if (currentResult)
                {
                    status = hypha::i18n::tr (processorRef.measureViewState() == KIRIN_MEASURE_VIEW_READY
                        ? "MEASUREMENT COMPLETE" : "Partial result");
                    status += "  " + processorRef.measureResultTime (filePresentation);
                }
                break;
            default: break;
        }
        if (status.isEmpty())
        {
           #if defined (KIRIN_HYPHA_U07Q)
            status = processorRef.qualification.status();
            if (! ready && status.startsWith ("U07Q | Prepared"))
            {
                if (const auto* reason = processorRef.qualification.startBlock())
                    status = hypha::i18n::tr (reason);
                else if ((processorRef.outputStates() & ~hypha::output_owner::bit (hypha::output_owner::State::signalMeasure)) != 0)
                    status = hypha::i18n::tr ("End the current audition first");
                else
                    status = hypha::i18n::tr ("U07Q: Waiting for start control");
            }
            else if (generation == 0 && ! status.startsWith ("U07Q | Publication failed")
                                     && ! status.startsWith ("U07Q | Interrupted"))
                status = "Prepare SIGNAL in the menu";
           #else
            status = ! ready && hypha::measure_face::substituteUnverifiedStoppedCopy (
                    processorRef.stoppedFamilyMissingForCopy(), true, blocked.toStdString())
                ? hypha::i18n::tr (hypha::measure_face::MeasureLayout::blockText (hypha::measure_face::unverifiedStoppedCopy))
                : (blocked.startsWith ("BLOCKED ") && blocked != "BLOCKED CONTROL")
                ? hypha::i18n::tr (hypha::measure_face::MeasureLayout::blockText (blocked))
                : generation == 0 ? hypha::i18n::tr (hypha::measure_face::MeasureLayout::blockText ("BLOCKED ADMISSION"))
                : hypha::i18n::tr (ready ? "Press Start to send a test signal"
                                         : "End other playback and wait for silence");
           #endif
        }
       #if ! defined (KIRIN_HYPHA_U07Q)
        if (hypha::output_owner::signalExportHoldNotice (isPost, processorRef.outputStates()))
            status = hypha::i18n::tr ("Wait for SIGNAL output to return before rendering.");
       #endif
        observatoryView.setMeasureStatusCaption (status);
        observatoryView.refreshResultRecord();
    }
    else if (measureMayDisclose && observatoryView.autoPresented())
    {
        const bool ready = processorRef.signalUserCanStart();
        observatoryView.setSignalControls (processorRef.signalUserGeneration(), ready, ready ? juce::String() : measurePreGuide.explain (processorRef, signalBlock()),
            ! ready && processorRef.stoppedFamilyMissingForCopy(), processorRef.signalUserActionId());
    }
    else
        observatoryView.setSignalControls (0, false);
    if (! measureMayDisclose || ! observatoryView.measureLiveSelected())
        observatoryView.setMeasureSound ({}, {}, {});
    if (measureMayDisclose && observatoryView.measureResponsePresented())
    {
        const auto token = processorRef.measureAbResponseToken();
        if (observatoryView.needsMeasureAbRefresh (token))
        {
            KirinMeasureAbView frame {};
            const auto state = processorRef.readMeasureAbResponse (frame);
            observatoryView.setMeasureAb (token, frame, state);
        }
    }
    else
        observatoryView.clearMeasureAbPresentation();
    observatoryView.advanceTimePresentation (juce::Time::getMillisecondCounterHiRes());
    // The Hybrid VU needle follows the audio thread's moving-coil state at frame rate
    // (HyphaVuLiveTap.h); the 100 ms meter publication stays the footer's and Capture's source.
    processorRef.vuLive().setEnabled (observatoryView.hybridVuVisible());
    if (! isPost)
    {
        const auto needle = hypha::lu_editor::refreshPre (observatoryView, processorRef);
        const bool open = observatoryView.hybridVuVisible() && observatoryView.metricFaceActive() && ! informationBlockedByBlind();
        processorRef.stageWatchPreNeedle (watchWindowId, open ? &needle : nullptr);
    }
    syncLanguage();
   #if defined (KIRIN_HYPHA_U07Q)
    qualificationControls.refreshLanguage();
   #endif
    observatoryView.setMeterMaterial (hypha::MeterMaterialPreference::shared().material());
    refreshAppearance();
    commitEditorSizeStateIfSettled (false);
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    const auto attachment = processorRef.takeCaptureWorkAttachmentResult();
    if (attachment.state == hypha::capture::WorkAttachmentResultState::attached)
        showToast ("Capture attached to Work");
    else if (attachment.state == hypha::capture::WorkAttachmentResultState::rejected)
    {
        if (attachment.code == "work_binding_changed")
            showRefusal ("Work connection changed. Not attached; save from MENU.");
        else if (attachment.code == "work_not_found")
            showRefusal ("Work unavailable. Not attached; save from MENU.");
        else if (attachment.code == "work_record_invalid"
                 || attachment.code == "work_write_failed"
                 || attachment.code == "destination_write_failed")
            showRefusal ("Not attached to Work. Save it from MENU instead.");
        else if (attachment.code == "request_write_failed"
                 || attachment.code == "artifact_invalid"
                 || attachment.code == "request_invalid")
            showRefusal ("Not attached to Work. Save it from MENU instead.");
        else
            showRefusal ("Not attached to Work. Save it from MENU instead.");
    }
#endif
    if (isPost) updatePost();
    else        updatePre();
    guardWatchTransient();
    refreshObservatory();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // A host may prepare stereo only after the editor opened (Cakewalk): the BLIND entry follows it.
    if (isPost) observatoryView.setLocalBlindEntryEnabled (processorRef.localBlindProductSupported()
                    && hypha::local_blind_ui::productEntryEnabled (processorRef.wrapperType));
    if (auto retry = std::exchange (liveMatchRetry, {}); retry && ! liveBlindOpen) retry();
    const bool liveFault = isPost && refreshLiveCompare();
    if (isPost)
    {
        if (chainWatchMenuUntil < nowSecs() || chainWatchMenuTicket != processorRef.restoreOrPairTicket())
            chainWatchMenu = {};
        processorRef.stageWatchChainAb (watchWindowId, informationBlockedByBlind() ? nullptr : &chainWatchMenu);
    }
    if (isPost) { serviceLiveCompareStartAfterReturn(); serviceAfterTailPress(); serviceReferenceRematch(); }
   #endif
    publishWatchWindow (true, watchRestoredView ? hypha::watch::Cause::restore : hypha::watch::Cause::host);
    watchRestoredView = false;
    serviceWatchRequest();
    watchUserTimeRange = 255;
    refreshPairPreview (false);
    // "Not ready yet" is over once its question or its measurement is up, whichever way it was said.
    if (toastText.isNotEmpty() && toastText == hypha::i18n::tr (hypha::measure_face::confirmationNotReady) && observatoryView.measureUnderWay())
    {
        refusalShown = toastText;
        endRefusal();
    }
    // "Waiting for PRE and POST" and "Stopping" end with their stage, not only with their three seconds.
    if (toastText.isNotEmpty()
        && ((toastText == hypha::i18n::tr (hypha::measure_face::MeasureLayout::acceptedRequest()) && observatoryView.measureConfirmed())
            || ((toastText == "Stopping AUTO" || toastText == "SIGNAL stop requested") && ! observatoryView.measureUnderWay())))
        toastUntil = 0.0, toastText.clear();
    updateHelpLine();
    refreshKeysList();
    refreshUpdateChecking();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (isPost && liveCompareAuto.hiddenStopNoticePending)
    {
        // Queued when a reopened window could not continue the AUTO that rested (INV-LC16). It waits
        // for another toast; a newer action, AUTO again or an interruption notice supersedes it.
        if (liveFault || liveCompareAuto.on)
            liveCompareAuto.hiddenStopNoticePending = false;
        else if (toastText.isEmpty())
        {
            liveCompareAuto.hiddenStopNoticePending = false;
            showToast ("AUTO stopped while hidden. Retry");
        }
    }
   #endif
}

void KirinHyphaEditor::applyObservedEditorSize (std::uint32_t stamp, hypha::observatory::EditorSize size)
{
    if (editorSizeStoredStamp != stamp)
    {
        editorSizeStateDirty = false;
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        // Return to the host's newly restored size, not the pre-REF one.
        if (referenceHoldsEditorSize()) referenceReturnSize = { size.width, size.height };
       #endif
    }
    editorSizeStoredStamp = stamp;
    editorSizeWritten = size;
    setSize (size.width, size.height);
}

void KirinHyphaEditor::commitEditorSizeStateIfSettled (bool force)
{
    constexpr double settleSeconds = 0.2;
    if (! editorSizeStateDirty
        || (! force && nowSecs() - editorSizeLastChangedAt < settleSeconds))
        return;
    editorSizeStateDirty = false;
    processorRef.notifyObservatoryEditorSizeChanged();
}

#include "PluginEditorLifecycleWatchPart.h"
