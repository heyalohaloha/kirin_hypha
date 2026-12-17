#include "PluginEditor.h"
#include "PluginEditorLu.h"
#include "HyphaMeterMaterialPreference.h"
#include "HyphaLocalBlindUiContract.h"
#include "HyphaLanguage.h"
#include "HyphaMeasureLive.h"
#include "HyphaDisplayNumber.h"

KirinHyphaEditor::~KirinHyphaEditor()
{
    hypha::owned_popup::registry().removeEditor (*this);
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
    KirinMeasureSoundView sound {};
    bool accepted = false;
    const auto isolated = processorRef.candidateMeasurementIsolated();
    const bool finish = frame && frame->version == KIRIN_OBSERVATORY_FRAME_VERSION
        && ! isolated && pairStatus == KIRIN_PAIR_STATUS_PAIRED
        && frame->signal_state == KIRIN_SIGNAL_STATE_ACTIVE && ! frame->meter_stalled
        && frame->meter.state == KIRIN_METER_SESSION_ACTIVE && frame->meter.channels == 2
        && frame->comparison_reason != KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH
        && frame->comparison_reason != KIRIN_COMPARISON_REASON_AUDITION_ACTIVE
        && frame->comparison_reason != KIRIN_COMPARISON_REASON_PRE_BYPASSED
        && frame->comparison_reason != KIRIN_COMPARISON_REASON_PRE_INACTIVE;
    const auto state = processorRef.pollMeasureSound (sound, finish, accepted);
    const bool playing = processorRef.isPlaying() && processorRef.heartbeatLive();
    // POST keeps its last LUFS-M through a pause; after a resume it is shown only once the current
    // run has a completed observation, even if MEASURE was not open across the stop (Astra 12-13 A-3).
    const bool localFresh = frame == nullptr || frame->version != KIRIN_OBSERVATORY_FRAME_VERSION
        || frame->signal_state != KIRIN_SIGNAL_STATE_ACTIVE || frame->meter.state != KIRIN_METER_SESSION_ACTIVE
        || frame->meter.reserved[0] != 0;
    const auto auCycle = playing && processorRef.analysisPairingLoopBlock()
        == hypha::live_compare::LoopPairingBlock::auCycle;
    const auto reading = hypha::measure_face::live (frame, isolated, pairStatus, state, sound, playing,
                                                    localFresh, auCycle);
    const auto token = processorRef.measureFilePresentation();
    if (isolated || pairStatus != KIRIN_PAIR_STATUS_PAIRED || token == 0
        || (frame && (frame->signal_state == KIRIN_SIGNAL_STATE_BYPASSED
            || frame->comparison_reason == KIRIN_COMPARISON_REASON_AUDITION_ACTIVE)))
        observatoryView.invalidateFinishedSound();
    else if (playing)
        observatoryView.resumeSound();
    juce::String summary;
    if (reading.paired)
    {
        const auto& point = sound.points[sound.count - 1];
        const auto soundNumber = [] (double value)
        {
            if (std::abs (value) < 0.05) value = 0.0;
            return hypha::display_number::withMinus (juce::String (value, 1));
        };
        summary = "PRE " + soundNumber (point.pre_lufs_m) + "   POST " + soundNumber (point.post_lufs_m)
                + " LUFS-M    " + juce::String::fromUTF8 (u8"Δ ") + soundNumber (point.delta_lu) + " LU";
        observatoryView.setMeasureFilePresentation (accepted ? token : 0);
        if (frame && accepted && token != 0)
            observatoryView.rememberSoundResult (token, summary, processorRef.measureResultTime (token), frame->meter);
    }
    else
    {
        const bool stopped = frame && frame->version == KIRIN_OBSERVATORY_FRAME_VERSION
            && ! playing && frame->signal_state == KIRIN_SIGNAL_STATE_INACTIVE
            && frame->comparison_reason != KIRIN_COMPARISON_REASON_AUDITION_ACTIVE
            && ! isolated && pairStatus == KIRIN_PAIR_STATUS_PAIRED;
        if (stopped && observatoryView.showFinishedSound (token, frame->meter)) return;
        observatoryView.setMeasureFilePresentation (0);
        sound = {};
        if (reading.local) summary = "POST " + juce::String (frame->meter.lufs_m, 1) + " LUFS-M";
    }
    observatoryView.setMeasureSound (sound, reading.hint, summary);
}

void KirinHyphaEditor::timerCallback()
{
    if (! isShowing()) hypha::owned_popup::registry().clearWindows (*this);
    // Native embedded-window restoration need not send a JUCE visibility event. This timer
    // survives a hidden SPACE frame timer and resumes it on the first showing editor tick.
    observatoryView.refreshSpaceVisibility();
    // Some DAWs retain a hidden editor. UI acquisition belongs only to a showing editor;
    // always-on Meter Session, Record and their workers continue independently.
    // A visible detached editor is also used by native hosts/tests before its peer is attached.
    // Once attached, ancestor visibility and minimisation are part of the showing contract.
    const auto showing = isVisible() && (getPeer() == nullptr || isShowing());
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
        // A retained editor keeps its explicitly chosen local TIME width while hidden.
        retireHiddenWatchView (false);
        if (meterResetDialog != nullptr)
        {
            meterResetDialog->exitModalState (0);
            meterResetDialog.reset();
        }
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
        // A Keep, LISTEN or MATCH press that has not started yet is dropped, never run later.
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
    const auto currentResult = observatoryView.acceptsMeasureFilePresentation (filePresentation);
    if (measureFileRequest != 0 && (! currentResult || measureFileChosenPresentation != filePresentation))
        cancelMeasureResultFile();
    // Explanation only. The processor remains the sole admission authority.
    const auto signalBlock = [&] () -> juce::String {
        if (! isPost) return "BLOCKED POST";
        const auto mode = processorRef.measureModePreference();
        if (mode != 0u && mode != 2u) return "BLOCKED MODE";
        if (! processorRef.signalUserGeneration()) return "BLOCKED ADMISSION";
       #if defined (KIRIN_HYPHA_U07Q)
        if (! processorRef.qualification.ready()) return "BLOCKED ADMISSION";
        if ((processorRef.outputStates() & ~hypha::output_owner::bit (hypha::output_owner::State::signalMeasure)) != 0)
            return "BLOCKED OUTPUT";
       #else
        if (processorRef.outputStates() != 0) return "BLOCKED OUTPUT";
       #endif
        return "BLOCKED CONTROL";
    };
    if (measureMayDisclose && observatoryView.measureResponsePresented())
    {
        const auto generation = processorRef.signalUserGeneration();
        const bool ready = generation != 0 && processorRef.signalUserCanStart();
        observatoryView.setSignalControls (generation, ready, ready ? juce::String() : signalBlock());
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
            status = generation == 0 ? hypha::measure_face::MeasureLayout::blockText ("BLOCKED ADMISSION")
                                     : ready ? "Press Start to send a test signal"
                                             : "End other playback and wait for silence";
           #endif
        }
        observatoryView.setMeasureStatusCaption (status);
    }
    else if (measureMayDisclose && observatoryView.autoPresented())
    {
        const bool ready = processorRef.signalUserCanStart();
        observatoryView.setSignalControls (processorRef.signalUserGeneration(), ready, ready ? juce::String() : signalBlock());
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
            showToast ("Work connection changed; Capture was not attached");
        else if (attachment.code == "work_not_found")
            showToast ("Connected Work is no longer available");
        else if (attachment.code == "work_record_invalid"
                 || attachment.code == "work_write_failed"
                 || attachment.code == "destination_write_failed")
            showToast ("Work could not be updated");
        else if (attachment.code == "request_write_failed"
                 || attachment.code == "artifact_invalid"
                 || attachment.code == "request_invalid")
            showToast ("Capture could not be attached");
        else
            showToast ("Kirin OS could not attach this Capture");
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
    const bool liveFault = isPost && refreshLiveCompare();
    if (isPost)
    {
        if (chainWatchMenuUntil < nowSecs() || chainWatchMenuTicket != processorRef.restoreOrPairTicket())
            chainWatchMenu = {};
        processorRef.stageWatchChainAb (watchWindowId, informationBlockedByBlind() ? nullptr : &chainWatchMenu);
    }
    if (isPost) { serviceLiveCompareStartAfterReturn(); serviceAfterTailPress(); serviceReferenceRematch(); requestKeepPair (true); }
   #endif
    publishWatchWindow (true, watchRestoredView ? hypha::watch::Cause::restore : hypha::watch::Cause::host);
    watchRestoredView = false;
    serviceWatchRequest();
    watchUserTimeRange = 255;
    refreshPairPreview (false);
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
            showToast ("AUTO stopped: editor hidden");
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

void KirinHyphaEditor::publishWatchWindow (bool showing, hypha::watch::Cause cause)
{
    bool blind = false;
    const auto view = showing ? readWatchView (blind) : hypha::watch::ViewCodes {};
    processorRef.setWatchWindow (watchWindowId, showing, view, cause, blind);
}

hypha::watch::ViewCodes KirinHyphaEditor::readWatchView (bool& blind)
{
    hypha::watch::ViewCodes view {};
    {
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        blind = blindRunning() || (referenceView.isVisible()
            && hypha::reference_ui::isBlindSession (referenceView.state().blindPhase));
        const auto restrictedReference = referenceView.isVisible()
            && referenceView.state().comparisonSlot == 3; // B's BALANCE has no wire view
        if (blind || restrictedReference) return {};
       #endif
        using Domain = hypha::observatory::Domain;
        using Range = hypha::observatory::TimeRange;
        using Target = hypha::observatory::ObservationTarget;
        view[2] = observatoryView.target() == Target::absolute ? 1 : 2;
        if (observatoryView.hybridVuVisible())
            view = { 1, 2, view[2], 0 };
        else
        {
            switch (observatoryView.domain())
            {
                case Domain::level:     view[0] = 1; view[1] = 1; break;
                case Domain::time:      view[0] = 2; break;
                case Domain::frequency: view[0] = 3; view[1] = 8; break;
                case Domain::space:     view[0] = 4; view[1] = 9; break;
                case Domain::reference: view[0] = 5; view[1] = 10; break;
                case Domain::measure:   return {}; // No Watch wire domain for MEASURE.
            }
            if (view[0] == 2)
            {
               #if KIRIN_HYPHA_PRE_DISPLAY
                view[1] = 3; // PRE TIME has the existing history page only.
               #else
                using Page = hypha::analysis_navigation::Page;
                switch (hypha::analysis_navigation::publicPage (analysisPage))
                {
                    case Page::meters:     view[1] = 3; break;
                    case Page::run:        view[1] = 4; break;
                    case Page::attack:     view[1] = 5; break;
                    case Page::perceptual: view[1] = 6; break;
                    case Page::absolute:   view[1] = 7; break;
                    case Page::spectrum:   break; // no agreed TIME/spectrum tuple
                }
               #endif
                switch (observatoryView.selectedTimeRange())
                {
                    case Range::seconds30: view[3] = 1; break;
                    case Range::minutes2:  view[3] = 2; break;
                    case Range::minutes10: view[3] = 3; break;
                    case Range::hours2:    view[3] = 4; break;
                    case Range::hours24:   view[3] = 5; break;
                }
            }
        }
    }
    return view;
}

void KirinHyphaEditor::publishUserWatchView()
{
    if (isVisible() && (getPeer() == nullptr || isShowing()))
        publishWatchWindow (true, hypha::watch::Cause::user);
}
