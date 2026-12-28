#include "PluginEditor.h"
#include "measure/LogicEditorAdmission.h"
#include "PluginEditorCurrentAutoItem.h"
#include "HyphaMeterMaterialPreference.h"
#include "HyphaNoteDialog.h"
#include "HyphaSnapshotSource.h"
#include "HyphaComparisonPresentation.h"
#include "HyphaLiveDeltaFramePoll.h"
#include "PluginEditorLu.h"
#include "PluginEditorObservatoryW5.h"

#include <algorithm>
#include <utility>
namespace hypha::measure_face
{
template<class Processor, class Panel, class Allowed>
auto bindProductUi (Processor& p, Panel& panel, Allowed allowed, int)
 -> decltype (p.requestProductMeasurement (std::declval<const ProductRequest&>()),
              p.prepareProductPlan (std::declval<const SignalSelection&>()),
              p.readProductSnapshots (std::declval<AutoSnapshot&>(), std::declval<SignalSnapshot&>()), void())
{
    panel.onLogicAutoPress = [&p] (auto generation) { return p.beginLogicAutoPress (generation); };
    panel.onLogicAutoPressRejected = [&p] (auto press, auto generation) {
        p.recordLogicAutoPress (press, generation, "ui_rejected");
    };
    panel.onMeasureRequest = [&p, &panel, allowed] (const ProductRequest& r) {
        if (const auto* reason = editorRefusal (r, allowed, [&]{ return p.signalUserGeneration(); },
                    [&]{ return p.signalUserCanStart(); }, [&]{ return panel.measureFileModeGeneration(); },
                    [&]{ return panel.autoPresented(); }, [&]{ return panel.measureResponsePresented(); }))
        {
            // Preserve the coarse receipt consumed by current diagnostics. This extra row shares its press.
            p.recordLogicAutoPress (r.logicPress, r.generation, "editor_rejected");
            if (r.logicPress) p.recordLogicAutoPress (r.logicPress, r.generation, reason);
            return false;
        }
        return p.requestProductMeasurement (r);
    };
    panel.onPlanChange = [&p, allowed] (const SignalSelection& plan) {
        if (allowed() && plan.usable()) p.prepareProductPlan (plan);
    };
    panel.readProductSnapshots = [&p] (AutoSnapshot& a, SignalSnapshot& s) {
        return p.readProductSnapshots (a, s);
    };
    bindCurrentAutoItemView (p, panel, allowed, 0);
    panel.screenReaderActive = current_item::screenReaderActive;
}
template<class Processor, class Panel, class Allowed>
void bindProductUi (Processor&, Panel&, Allowed, long) {} // UI branch before sig integration
}

#include <cstddef>

using hypha::COL_LED_BLUE;
using hypha::COL_MUTED;
#include "PluginEditorObservatoryPairHelpers.h"

void KirinHyphaEditor::applyPresentationContext()
{
    const auto context = logicalPresentationContext();
    nameField.setPresentationContext (context);
    feedbackStrip.setPresentationContext (context);
#if ! KIRIN_HYPHA_PRE_DISPLAY
    spectrumView.setPresentationContext (context);
    perceptualView.setPresentationContext (context);
    absoluteView.setPresentationContext (context);
    attackView.setPresentationContext (context);
    referenceView.setPresentationContext (context);
    referenceAccessView.setPresentationContext (context);
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
    referenceAppEntry.setPresentationContext (context);
   #endif
    localBlindView.setPresentationContext (context);
    timePageNavigation.setPresentationContext (context);
    spectrumToggle.setPresentationContext (context);
    spectrumSizeToggle.setPresentationContext (context);
#endif
}

void KirinHyphaEditor::configureMeterContext()
{
    observatoryView.setSpaceLiveTap (&processorRef.spaceLive());
    observatoryView.setMeterContext (processorRef.meterContextPreference());
    observatoryView.setMeterMaterial (hypha::MeterMaterialPreference::shared().material());
    observatoryView.levelSplit.stored = [this] { return hypha::level_split::Handle::Stored { processorRef.levelSplitRestoreCount(), processorRef.levelSplitPreference() }; }; observatoryView.levelSplit.setPosition (processorRef.levelSplitPreference()); observatoryView.levelSplit.onChosen = [this] (int p) { processorRef.setLevelSplitPreference (p); };
    observatoryView.setScaleMode (processorRef.scaleModePreference());
    observatoryView.onContextChange = [this] (hypha::meter_context::MeterContext context)
    { applyMeterContextChoice (context); };
    observatoryView.onScaleChange = [this] (hypha::meter_context::ScaleMode scale)
    {
        observatoryView.setScaleMode (scale);
        processorRef.setScaleModePreference (scale);
    };
    // Never forward an AUTO / exact plan request to the older unparameterised Start.
    // All three ports must exist together before the editor can enable product actions.
    if (isPost)
        hypha::measure_face::bindProductUi (processorRef, observatoryView, [this] {
            return isVisible() && (getPeer() == nullptr || isShowing()) && ! informationBlockedByBlind();
        }, 0);
    observatoryView.onExpandMeasure = [this] {
        if (getWidth() < 900 && sizeConstrainer.getMaximumWidth() >= 900)
            setSize (900, 600);
    };
    observatoryView.onSignalRequest = [this] (bool start, auto generation, auto revision)
    {
        using Action = hypha::signal_measure::NativeCallback::UserAction;
        requestSignal (start ? Action::start : Action::stop, generation, revision);
    };
   #if ! defined (KIRIN_HYPHA_U07Q)
    hypha::measure_face::deviceBufferHost() = juce::PluginHostType().type;
    observatoryView.deviceBufferUnchosen = [this] {
        if (informationBlockedByBlind()) return false;
        const auto device = processorRef.deviceBufferMenu();
        return device.eligible && device.confirmed == 0;
    };
    observatoryView.onChooseDeviceBuffer = [this] (juce::Component& anchor) { showOperationsMenu (&anchor); };
   #endif
    observatoryView.onStopPreTestSignal = [this] (auto generation) {
        return processorRef.stopSignalFromPre (generation);
    };
    observatoryView.onMeasureAbViewChanged = [this] { cancelMeasureResultFile(); };
    observatoryView.onMeasureModeChanged = [this] (auto mode)
    {
        cancelMeasureResultFile();
        processorRef.setMeasureModePreference (mode);
    };
    observatoryView.restoreMeasureMode (processorRef.measureModePreference());
    observatoryView.onAutoPlanChanged = [this] (auto plan) { processorRef.setAutoPlanPreference (plan); };
    observatoryView.restoreAutoPlanMinutes (static_cast<int> (kirin_hypha_auto_plan_minutes (0)),
                                            static_cast<int> (kirin_hypha_auto_plan_minutes (1)));
   #if ! defined (KIRIN_HYPHA_U07Q)
    observatoryView.onAutoContinuationChosen = [this] (bool resume) { processorRef.setAutoContinuation (resume); };
   #endif
    observatoryView.restoreAutoPlan (processorRef.autoPlanPreference());
    feedbackStrip.onSaveAgain = observatoryView.onMeasureSaveFile = [this] (auto token) { chooseMeasureResultFile (token); };
    observatoryView.readResultContext = [this] (auto token) { return processorRef.measureResultContext (token); }, observatoryView.keepResultsIn (processorRef.keptResults);
    observatoryView.onMeasureAbPin = [this] (std::uint64_t token, std::uint8_t slot) { pinMeasureAbResult (token, slot); };
    observatoryView.onDomainMenu = [this] { showDomainMenu(); };
    observatoryView.onSizeMenu = [this] { showSizeMenu(); };
    observatoryView.onOperationsMenu = [this] { showOperationsMenu(); };
    observatoryView.onGuideDetails = [this] { showGuideInformationMenu(); };
    observatoryView.onFeedbackDetails = [this] { showFeedbackInformationMenu(); };
    observatoryView.onTimeRangeMenu = [this] { showTimeRangeMenu(); };
    observatoryView.onStop = [this] { dropWaitingRequests(); processorRef.stopPair(); };
    observatoryView.onReset = [this] { requestMeterSessionReset(); };
    observatoryView.onClearPeakClipHolds = [this] { requestPeakClipClear(); };
    observatoryView.onVuLiveReading = [this] { return processorRef.vuLive().reading(); };
    observatoryView.onStoppedMaximumHost = [this] { return processorRef.hasFreshHostStopForMaximumPeak(); };
    observatoryView.onHybridVuChange = [this] (bool visible)
    {
        processorRef.vuLive().setEnabled (visible);
        processorRef.setManualHybridVuSelection (
            observatoryView.manualHybridVuVisible());
        resized();
        if (visible) observatoryView.toFront (false);
        publishUserWatchView(); // this callback comes only from the explicit VU toggle
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        syncAnalysisDemand();
       #endif
    };
    observatoryView.onVuCalibrationMenu = [this]
    {
        const auto scope = processorRef.hybridVuCalibrationScope();
        if (scope.isEmpty()) { showActionNotice ("VU calibration: connecting; try again in a moment"); return; }
        juce::PopupMenu menu;
        menu.setLookAndFeel (&textLookAndFeel);
        for (std::size_t index = 0; index < hypha::vu_calibration::choices.size(); ++index)
            menu.addItem (static_cast<int> (index) + 1,
                hypha::vu_calibration::label (hypha::vu_calibration::choices[index]), true,
                observatoryView.vuCalibration() == hypha::vu_calibration::choices[index]);
        const juce::Component::SafePointer<KirinHyphaEditor> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (
            &observatoryView.vuCalibrationAnchor()).withDeletionCheck (*this)
                .withStandardItemHeight (hypha::ui_contract::pairMenuItemHeight)
                .withMinimumWidth (hypha::ui_contract::pairMenuMinimumWidth), [safe, scope] (int result)
        {
            if (safe == nullptr || result < 1
                || result > static_cast<int> (hypha::vu_calibration::choices.size())) return;
            if (scope != safe->processorRef.hybridVuCalibrationScope())
                safe->showRefusal ("Chain changed. VU kept. Select again.");
            else if (! (safe->pendingVuWrite = safe->processorRef.setHybridVuCalibrationDeferred (
                    hypha::vu_calibration::choices[static_cast<std::size_t> (result - 1)], scope)))
                safe->showRefusal ("VU calibration could not be saved. Previous setting retained.");
            safe->observatoryView.setVuCalibration (safe->processorRef.refreshHybridVuCalibration(),
                safe->processorRef.hybridVuCalibrationScope().isNotEmpty());
        });
    };
    observatoryView.setVuCalibration (processorRef.refreshHybridVuCalibration(),
                                    processorRef.hybridVuCalibrationScope().isNotEmpty());
    hypha::lu_editor::configure (observatoryView, processorRef);
}


void KirinHyphaEditor::visibilityChanged()
{
    if (const auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        manager != nullptr && manager->isThisTheMessageThread())
        syncEditorPresentationCadence (isVisible() && (getPeer() == nullptr || isShowing()));
    if (! isVisible())
    {
        if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
            manager != nullptr && manager->isThisTheMessageThread())
        {
           #if (JUCE_WINDOWS || JUCE_MAC) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
            referenceAppEntry.retireWaitPresentation();
           #endif
            retireHiddenWatchView (true);
        }
        heldShortcutKeys.clear();
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        processorRef.setReferenceViewPresented (false, this);
       #endif
        hypha::owned_popup::registry().clearWindows (*this);
    }
    if (isVisible())
    {
        // The display the editor opened on decides the magnified steps; a size that is not a step
        // there lands on the nearest one.
        updateResizeLimits();
        const auto allowed = sizeConstrainer.allowedSize ({ getWidth(), getHeight() });
        if (allowed.width != getWidth() || allowed.height != getHeight())
            setSize (allowed.width, allowed.height);
    }
    refreshPairPreview (true);
    refreshAppearance();
    // Some hosts snapshot non-parameter state when the editor becomes hidden, before destroying
    // it. Mark the already-updated exact dimensions dirty at that boundary as well as in dtor.
    if (! isVisible())
    {
        if (measureFileRequest != 0) cancelMeasureResultFile();
        if (meterResetDialog != nullptr)
        {
            meterResetDialog->exitModalState (0);
            meterResetDialog.reset();
        }
        infoDialog.reset();
        commitEditorSizeStateIfSettled (true);
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        if (localBlindOpen) processorRef.cancelLocalBlindProductSession();
        // Pro Tools can hide an editor without destroying it when another insert is opened.
        // The editor owns one typed optional-analysis request and releases it at this boundary.
        syncAnalysisDemand();
        attackView.releaseCachedChrome();
       #endif
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    else if (isPost)
        syncAnalysisDemand();
   #endif
}

void KirinHyphaEditor::refreshObservatory()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // Same-domain host restore can leave an old subpage in this live editor.
    leaveDrumOutsideTrack();
    if (localBlindOpen && ! processorRef.localBlindProductSupported())
        refreshLocalBlindProduct();
   #endif
    const bool surroundMeasurement = processorRef.surroundMeasurementOnly();
    observatoryView.setSurroundMeasurementOnly (surroundMeasurement);
    observatoryView.setMeasurementFormatHeld (processorRef.measurementFormatHeld(), ! processorRef.measurementFormatHeld() || processorRef.isRecording());
    if (surroundMeasurement
        && observatoryDomain != hypha::observatory::Domain::level
        && observatoryDomain != hypha::observatory::Domain::time)
        setObservatoryDomain (hypha::observatory::Domain::level);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    syncAnalysisDemand();
    observatoryView.setCandidateMeasurementIsolated (processorRef.candidateMeasurementIsolated());
    if (liveBlindOpen) { refreshLiveBlind(); return; }
    if (localBlindOpen)
    {
        const auto now = nowSecs();
        if (now - localBlindPresentationAt >= 0.1)
        {
            localBlindPresentationAt = now;
            refreshLocalBlindProduct();
        }
        return;
    }
   #endif
    const auto presentationNow = nowSecs();
    const auto hostHeartbeat = processorRef.hostProcessHeartbeatValue();
    if (hostHeartbeat != observedHostProcessHeartbeat)
    {
        observedHostProcessHeartbeat = hostHeartbeat;
        observedHostProcessHeartbeatAt = presentationNow;
    }
    constexpr double hostRecordingStaleSeconds = 0.35;
    const bool hostRecording = hostHeartbeat != 0u && processorRef.isHostRecording()
        && presentationNow - observedHostProcessHeartbeatAt <= hostRecordingStaleSeconds;
    const bool hybridPreferenceChanged = observatoryView.setHybridVuOnRecordEnabled (
        processorRef.hybridVuOnRecordPreference());
    observatoryView.setVuCalibration (processorRef.refreshHybridVuCalibration(),
                                    processorRef.hybridVuCalibrationScope().isNotEmpty());
    const bool hostRecordingChanged = observatoryView.setHostRecording (hostRecording);
    if (hybridPreferenceChanged || hostRecordingChanged)
    {
        resized();
        if (observatoryView.hybridVuVisible())
            observatoryView.toFront (false);
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        syncAnalysisDemand();
       #endif
    }
    const auto role = isPost ? hypha::observatory::Role::post : hypha::observatory::Role::pre;
    const bool referenceOwned = isPost && processorRef.stereoWorkflowsSupported()
                             && processorRef.licenseIsOs();
    if (observatoryView.isReferenceOwned() != referenceOwned)
        observatoryView.setReferenceOwned (referenceOwned);
    if (!watchTransient.base)
    {
    auto restoredDomain = hypha::observatory::domainFromState (
        role, processorRef.observatoryDomainPreference());
    if (!watchTransient.ownsLocalTime && restoredDomain != observatoryDomain)
    {
        watchRestoredView = true;
        setObservatoryDomain (restoredDomain);
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (! watchTransient.ownsLocalTime)
    {
        const auto serial = processorRef.legacyTimeRestoreSerial();
        if (serial != seenLegacyTimeRestore)
        {
            seenLegacyTimeRestore = serial;
            if (restoredDomain == hypha::observatory::Domain::time)
            {
                watchRestoredView = true;
                setAnalysisPage (processorRef.timePagePreference());
            }
        }
    }
   #endif
    const auto restoredTarget = hypha::observatory::targetFromState (
        role, processorRef.observatoryTargetPreference());
    if (restoredTarget != observatoryView.preferredTarget())
    {
        watchRestoredView = true;
        observatoryView.setTarget (restoredTarget);
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        spectrumView.setAbsoluteObservation (
            restoredTarget == hypha::observatory::ObservationTarget::absolute);
        if (analysisPage == AnalysisPage::spectrum) configureSpectrumAnalysis();
       #endif
    }
    const auto restoredRange = hypha::observatory::timeRangeFromState (
        processorRef.observatoryTimeRangePreference());
    if (!watchTransient.ownsLocalTime && restoredRange != observatoryView.selectedTimeRange())
    {
        const bool userRange = watchUserTimeRange == hypha::observatory::stateValue (restoredRange);
        watchRestoredView = watchRestoredView || !userRange;
        observatoryView.setTimeRange (restoredRange);
        if (userRange && !watchRestoredView) publishUserWatchView();
    }
    observatoryView.levelSplit.setPosition (processorRef.levelSplitPreference());
    }
    if (processorRef.meterContextPreference() != observatoryView.meterContext())
    {
        observatoryView.setMeterContext (processorRef.meterContextPreference());
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        leaveDrumOutsideTrack();
        updateTimePageNavigation();
       #endif
    }
    if (processorRef.scaleModePreference() != observatoryView.scaleMode())
        observatoryView.setScaleMode (processorRef.scaleModePreference());
    updateResizeLimits();
    const auto restoredSize = juce::jmin ((size_t) processorRef.spectrumSizePreference(), hypha::observatory::sizePresets.size() - 1u);
    const auto sizeStamp = processorRef.observatoryEditorSizePreference();
    const auto stored = hypha::observatory::unpackEditorSize (sizeStamp);
    const auto restoredEditorSize = hypha::observatory::validEditorSize (stored.width, stored.height) ? sizeConstrainer.allowedSize (stored) : stored;
    if (hypha::observatory::validEditorSize (restoredEditorSize.width, restoredEditorSize.height)
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        // The old saved restoredEditorSize is not a new host restore while REF holds its temporary window.
        && (! referenceHoldsEditorSize() || sizeStamp != editorSizeStoredStamp)
       #endif
        && (sizeStamp != editorSizeStoredStamp
            || restoredEditorSize.width != getWidth() || restoredEditorSize.height != getHeight()))
    {
        observatorySizeIndex = restoredSize;
        applyObservedEditorSize (sizeStamp, restoredEditorSize);
    }
    KirinObservatoryFrame frame = observatoryView.frameForPoll();
    KirinLevelSnapshot levelSnapshot {};
    levelSnapshot.frame = frame;
    std::vector<KirinMeterHistoryEntry> levelHistory;
    const auto levelAbsolute = observatoryDomain == hypha::observatory::Domain::level
        && observatoryView.target() == hypha::observatory::ObservationTarget::absolute;
    const auto latestOnly = ! observatoryView.fullCockpit();
    const auto levelOutput = static_cast<size_t> (
        juce::jlimit (128, 600, observatoryView.bodyBounds().getWidth() * 2));
    const bool levelReady = levelAbsolute
        && processorRef.pollLevelSnapshot (
            levelSnapshot, levelHistory, chainPoints,
            observatoryView.fullCockpit() ? 600u : 0u,
            observatoryView.fullCockpit() ? levelOutput : 0u,
            observatoryView.levelChainRevision (latestOnly), latestOnly);
    // Keep the standalone observation for lifecycle/command decisions. LEVEL itself publishes
    // only complete packets; a busy writer cannot clear and then recreate its history.
    const bool frameAvailable = levelReady || (observatoryView.w5LevelVisible()
        ? hypha::observatory::pollLiveDeltaFrame (frame,
            [this] (KirinObservatoryFrame& next) { return processorRef.pollObservatoryFrame (next); })
        : processorRef.pollObservatoryFrame (frame));
    if (levelReady)
        frame = levelSnapshot.frame;
    KirinMeterSessionV2 coverage {};
    const auto coverageStatus = hypha::snapshots::Source (processorRef).session (coverage);
    observatoryView.refreshStoppedMaximumHost(); // invalidate presentation even while packets are retained
    const bool retainPacket = observatoryView.retainSessionPoll (
        frameAvailable ? &frame : nullptr, &coverage, coverageStatus,
        levelAbsolute ? levelReady : frameAvailable, juce::Time::getMillisecondCounterHiRes());
    if (! retainPacket && levelAbsolute)
        observatoryView.setLevelObservation (levelReady ? &levelSnapshot : nullptr,
            std::move (levelHistory), chainPoints.data(), frameAvailable ? &frame : nullptr);
    else if (! retainPacket)
    {
        observatoryView.setObservatoryFrame (frame, frameAvailable);
        observatoryView.clearChainObservation();
    }
    const bool watchBase = watchTransient.base.has_value(), comparisonHidden = informationBlockedByBlind();
    if (retainPacket && ! comparisonHidden && ! watchBase && observatoryView.w5LevelVisible())
        observatoryView.expireW5Level(); // Retain only the accepted packet on its existing deadline.
    else
        refreshObservatoryW5 (observatoryView, processorRef, frame, frameAvailable && ! retainPacket && ! comparisonHidden, watchBase);
    stageObservatoryWatchTimePair (observatoryView, processorRef, watchWindowId, comparisonHidden, observatoryDomain, frame, frameAvailable && ! retainPacket, watchBase);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    spectrumView.setComparisonStatus (
        frameAvailable
            && observatoryView.target() == hypha::observatory::ObservationTarget::delta
            ? hypha::comparison_presentation::spectrumStatusText (
                  frame.comparison_state, frame.comparison_reason)
            : juce::String());
   #endif
    stageObservatoryWatchMeterDetail (observatoryView, processorRef, watchWindowId, frame, frameAvailable && ! retainPacket && ! informationBlockedByBlind());
    if (frameAvailable) refreshComparisonNotice (frame);
    refreshMissingPairRepair (frameAvailable && ! comparisonHidden ? &frame : nullptr);
    if (! retainPacket && (! levelAbsolute || levelReady))
        observatoryView.setWatchDisplay (observatoryWatchDisplay, haveObservatoryWatchDisplay);
    observatoryView.setShortTermLoudness (processorRef.useShortTermLoudness());
    const auto pairStatus = processorRef.pairStatus();
    if (observatoryView.measureLiveSelected() && ! comparisonHidden && measureFileRequest == 0)
        refreshMeasureSound (frameAvailable ? &frame : nullptr, pairStatus);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (isPost)
        refreshReferenceAudition (frame, frameAvailable, pairStatus);
   #endif

    if (observatoryDomain == hypha::observatory::Domain::time
        && observatoryView.capabilities().historyRange)
    {
        refreshTimeSnapshot();
    }
    else if (! retainPacket && observatoryDomain == hypha::observatory::Domain::level
             && observatoryView.fullCockpit() && ! levelAbsolute)
    {
        std::vector<KirinMeterHistoryEntry> history;
        if (processorRef.pollMeterDeltaHistory (KIRIN_METER_HISTORY_10_HZ, history,
                                                600u, levelOutput))
            observatoryView.setHistory (std::move (history));
    }
    const auto badge = isPost ? hypha::pair_labels::connectedBadge (badgeNames, processorRef, nowSecs()) : juce::String();
    const auto sourceName = ! isPost ? processorRef.preName() : badge.isNotEmpty() ? badge : processorRef.pairDisplayName();
    observatoryView.setConnection (observatoryPairText (isPost, pairStatus, sourceName),
                                   observatoryPairColour (isPost, pairStatus),
                                   observatoryConnectionState (isPost, pairStatus));
    const auto previousBody = observatoryView.bodyBounds();
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    const auto connection = processorRef.pendingPreDisplayConnection();
    const bool connectionPending = connection.validAt (juce::Time::currentTimeMillis());
    if (connectionPending)
    {
        const auto title = connection.workTitle.isNotEmpty()
            ? connection.workTitle : connection.workId;
        const auto primary = "CONNECT  " + title.substring (0, 36);
        observatoryView.setGuide (primary, {}, true);
    }
    else
    {
        const auto display = processorRef.preDisplaySnapshot();
        if (display.primary.isNotEmpty() || display.detail.isNotEmpty()
            || display.stateText.isNotEmpty())
        {
            auto detail = display.detail;
            if (display.stateText.isNotEmpty() && ! detail.contains (display.stateText))
                detail = detail.isEmpty() ? display.stateText
                                          : detail + "  " + display.stateText;
            observatoryView.setGuide (display.primary, detail,
                                      display.sectionActive || display.cueActive);
        }
        else
            observatoryView.clearGuide();
    }
#else
    observatoryView.clearGuide();
#endif
    if (previousBody != observatoryView.bodyBounds())
        resized();
}
#include "PluginEditorObservatoryComparisonNotice.h"
#include "PluginEditorMissingPairRepair.h"
