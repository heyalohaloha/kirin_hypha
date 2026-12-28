#include "PluginEditor.h"
#include "HyphaTimeFrameSource.h"
#include "HyphaSnapshotSource.h"

#if ! KIRIN_HYPHA_PRE_DISPLAY
#include "HyphaAbsoluteHandoff.h"
namespace
{
namespace ui = hypha::ui_contract;

}

void KirinHyphaEditor::configureSpectrumCallbacks()
{
    spectrumView.setInputLayoutChannels (processorRef.getTotalNumInputChannels());
    spectrumView.setDisplaySettings (processorRef.displaySettings.get());
    spectrumView.setAverageChoice (processorRef.spectrumAverage.get());
    spectrumView.onAverageChange = [this] (auto value) { processorRef.setSpectrumAveragePreference (value); };
    spectrumView.onChannelModeChange = [this] (uint8_t channelMode)
    {
        const auto previous = processorRef.spectrumDisplaySelection();
        const auto previousSingle = processorRef.spectrumSingleChannelMode();
        const bool accepted = processorRef.setSpectrumDisplaySelection (
            channelMode,
            observatoryView.target() == hypha::observatory::ObservationTarget::absolute);
        if (accepted)
        {
            if (previous != processorRef.spectrumDisplaySelection()
                || previousSingle != processorRef.spectrumSingleChannelMode())
                processorRef.updateHostDisplay (
                    juce::AudioProcessorListener::ChangeDetails {}.withNonParameterStateChanged (true));
            observatoryView.setDeltaTargetEnabled (
                channelMode != KIRIN_SPECTRUM_SELECTION_MID_SIDE);
            syncAnalysisDemand();
        }
        return accepted;
    };
    spectrumView.onScopeChange = [this] (bool low)
    {
        processorRef.setSpectrumLowScope (low);
        syncAnalysisDemand();
        return true;
    };
    spectrumView.onSubviewChange = [this]
    {
        observatoryView.setDeltaTargetEnabled (spectrumView.isPsbObservation()
            || processorRef.spectrumDisplaySelection() != KIRIN_SPECTRUM_SELECTION_MID_SIDE);
        configureSpectrumAnalysis();
    };
    if (hypha::analysis_navigation::drumEntryInRelease)
    {
        // The DRUM band is the view's own state; the engine follows it and PRE follows the engine.
        attackView.onBandChange = [this] (std::uint8_t band) {
            nextDrumSummaryMs = 0.0;
            processorRef.setAttackBand (band);
        };
        attackView.singleRequestSource = [this] (const KirinAttackSingleV2Request& request, std::uint64_t& token) {
            return hypha::snapshots::Source (processorRef).requestSingle (request, token);
        };
        attackView.singleCancelSource = [this] (std::uint64_t token) {
            hypha::snapshots::Source (processorRef).cancelSingle (token);
        };
        attackView.bandEnvelopeSource = [this] (std::int64_t sample, KirinAttackBandHitEnvelope& out)
        { return processorRef.pollAttackBandEnvelope (sample, out); };
    }
}

void KirinHyphaEditor::leaveDrumOutsideTrack()
{
    if (analysisPage == AnalysisPage::attack
        && ! hypha::analysis_navigation::publicDrumAvailable (
            hypha::meter_context::drumAttackAvailable (processorRef.meterContextPreference())))
        setAnalysisPage (AnalysisPage::attack); // The release policy maps a legacy DRUM page to HISTORY.
}

void KirinHyphaEditor::setAnalysisPage (AnalysisPage page)
{
    tooltip.hideTip();
    page = hypha::analysis_navigation::publicPage (page,
        hypha::meter_context::drumAttackAvailable (processorRef.meterContextPreference()));
    if (! isPost || analysisPage == page)
        return;
    clearAnalysisOwnerLabel();
    spectrumView.clearSnapshot();
    perceptualView.clearSnapshot();
    absoluteView.clearSnapshot();
    attackView.retireV2();
    nextDrumSummaryMs = 0.0;
    attackView.clearSnapshot();
    cachedAttackEvents = {};
    cachedAttackWaveform = {};
    cachedAttackDetails = {};
    cachedAttackPreWaveform = {};
    cachedAttackPreDetails = {};
    cachedAttackPairEvents = {};
    cachedAttackStats = {};
    cachedAttackBand = {};
    cachedAttackLatest = -1;
    cachedAttackRate = 0;
    cachedAttackGeneration = 0;
    analysisPage = page;
    // A reopened editor starts at ALL while the engine may still hold an earlier choice.
    if (page == AnalysisPage::attack)
    {
        attackView.beginSnapshotV2();
        processorRef.setAttackBand (attackView.band());
    }
    sharpnessUsesAbsolute = page == AnalysisPage::perceptual
        && processorRef.pairStatus() != KIRIN_PAIR_STATUS_PAIRED;
    absoluteView.setSharpnessOnly (sharpnessUsesAbsolute);
    observatoryView.setAnalysisPage (page);
    const bool analysisOpen = hypha::analysis_navigation::isAnalysis (page);
    observatoryView.setRunSummaryMode (page == AnalysisPage::run);
    updateAnalysisBodyPresentation();
    spectrumSizeToggle.setVisible (false);
    spectrumToggle.setVisible (false);
    timePageNavigation.setPage (page);
    updateTimePageNavigation();
    setEditorPresentationRate (page == AnalysisPage::absolute || sharpnessUsesAbsolute
                    ? ui::absoluteTimelineSourceHz
                    : analysisOpen ? ui::spectrumPresentationHz
                                   : ui::preDisplayPresentationHz);
    resized();
    repaint();
    if (page == AnalysisPage::spectrum)
        configureSpectrumAnalysis();
    else
        syncAnalysisDemand();
}

void KirinHyphaEditor::configureSharpnessAnalysis (int pairStatus)
{
    if (analysisPage != AnalysisPage::perceptual)
        return;
    const bool useAbsolute = pairStatus != KIRIN_PAIR_STATUS_PAIRED;
    if (useAbsolute == sharpnessUsesAbsolute)
        return;

    sharpnessUsesAbsolute = useAbsolute;
    perceptualView.clearSnapshot();
    absoluteView.clearSnapshot();
    absoluteView.setSharpnessOnly (sharpnessUsesAbsolute);
    updateAnalysisBodyPresentation();
    setEditorPresentationRate (sharpnessUsesAbsolute ? ui::absoluteTimelineSourceHz
                                        : ui::spectrumPresentationHz);
    syncAnalysisDemand();
    repaint();
}

void KirinHyphaEditor::updateTimePageNavigation()
{
    const bool time = observatoryDomain == hypha::observatory::Domain::time;
    const bool direct = time && observatoryView.experienceFamily()
        == hypha::observatory::ExperienceFamily::observatory;
    timePageNavigation.setDirect (direct);
    timePageNavigation.setDrumAvailable (
        hypha::meter_context::drumAttackAvailable (processorRef.meterContextPreference()));
    timePageNavigation.setRunAvailable (true);
    timePageNavigation.setPage (analysisPage);
    timePageNavigation.setVisible (time);
}

void KirinHyphaEditor::configureSpectrumAnalysis()
{
    if (analysisPage != AnalysisPage::spectrum) return;
    const bool absolute = observatoryView.target() == hypha::observatory::ObservationTarget::absolute;
    if (! spectrumView.isPsbObservation() && ! absolute
        && processorRef.spectrumDisplaySelection() == KIRIN_SPECTRUM_SELECTION_MID_SIDE)
    {
        const auto single = processorRef.spectrumSingleChannelMode();
        processorRef.setSpectrumDisplaySelection (single, false);
        spectrumView.setDisplaySelection (single);
        showActionNotice ("Delta: one view. Use POST for M/S");
    }
    const bool midSide = ! spectrumView.isPsbObservation() && absolute
        && processorRef.spectrumDisplaySelection() == KIRIN_SPECTRUM_SELECTION_MID_SIDE;
    if (! spectrumView.isPsbObservation())
    {
        spectrumView.setDisplaySelection (processorRef.spectrumDisplaySelection());
        spectrumView.setLowScope (processorRef.spectrumLowScope());
    }
    observatoryView.setDeltaTargetEnabled (! midSide || spectrumView.isPsbObservation());
    spectrumView.setAbsoluteObservation (absolute);
    syncAnalysisDemand();
}

hypha::analysis::Demand KirinHyphaEditor::desiredAnalysisDemand() const noexcept
{
    if (isPost && analysisOwnerToken != 0 && isShowing() && !localBlindOpen && !liveBlindOpen
        && observatoryView.hybridVuVisible() && observatoryView.metricFaceSelection() == hypha::metric_needle::Face::sharp
        && observatoryView.lu().available() && processorRef.activelyProcessingPlayback())
        return {processorRef.pairStatus() == KIRIN_PAIR_STATUS_PAIRED
            ? hypha::analysis::Kind::sharpDelta : hypha::analysis::Kind::sharpAbsolute, KIRIN_SPECTRUM_CHANNEL_LR};
    return hypha::analysis::forSurface ({
        analysisSurfaceShowing(), analysisPage, spectrumView.isPsbObservation(),
        observatoryView.target() == hypha::observatory::ObservationTarget::absolute,
        processorRef.spectrumDisplaySelection() == KIRIN_SPECTRUM_SELECTION_MID_SIDE,
        sharpnessUsesAbsolute, processorRef.spectrumSingleChannelMode(),
        hypha::analysis_navigation::publicDrumAvailable (
            hypha::meter_context::drumAttackAvailable (processorRef.meterContextPreference())),
        processorRef.spectrumLowScope() });
}

bool KirinHyphaEditor::analysisSurfaceShowing() const noexcept
{
    return isPost && analysisOwnerToken != 0 && isShowing() && ! localBlindOpen && ! liveBlindOpen
        && ! observatoryView.hybridVuVisible()
        && hypha::analysis_navigation::isAnalysis (analysisPage);
}

bool KirinHyphaEditor::externalAnalysisBodyShowing() const noexcept
{
    return isPost && hypha::analysis_navigation::isAnalysis (analysisPage)
        && ! observatoryView.recordBodyActive();
}

void KirinHyphaEditor::updateAnalysisBodyPresentation()
{
    const bool external = externalAnalysisBodyShowing();
    observatoryView.setExternalAnalysisBodyActive (external);
    spectrumView.setVisible (external && analysisPage == AnalysisPage::spectrum);
    perceptualView.setVisible (
        external && analysisPage == AnalysisPage::perceptual && ! sharpnessUsesAbsolute);
    absoluteView.setVisible (
        external && (analysisPage == AnalysisPage::absolute || sharpnessUsesAbsolute));
    attackView.setVisible (external && hypha::analysis_navigation::drumEntryInRelease
        && analysisPage == AnalysisPage::attack);
}

void KirinHyphaEditor::syncAnalysisDemand()
{
    spectrumView.setAnimationVisible (! observatoryView.hybridVuVisible());
    const auto demand = desiredAnalysisDemand();
    if (hypha::analysis::active (demand))
        processorRef.setAnalysisDemand (analysisOwnerToken, demand);
    else
    {
        clearAnalysisOwnerLabel();
        processorRef.releaseAnalysisDemand (analysisOwnerToken);
    }
}

void KirinHyphaEditor::clearAnalysisOwnerLabel()
{
    analysisOwnerLabel.clear();
    for (auto& gate : analysisLineGates) gate.clear();
    analysisLineMode = -1;
    analysisOwnerReadBusy = analysisLineReadBusy = false;
    analysisLastPresentedSource = {};
    for (auto& gate : attackReadGates) gate.clear();
    attackReadBusy = {};
    attackView.setPresentationBusyHidden (false);
    spectrumView.setAnalysisOwnerNames ({});
    perceptualView.setAnalysisOwnerNames ({});
    absoluteView.setAnalysisOwnerNames ({});
}

juce::String KirinHyphaEditor::refreshAnalysisOwnerLabel (bool liveInput)
{
    using namespace hypha::analysis_presentation;
    const auto before = processorRef.analysisPresentationSource();
    juce::String label;
    const auto status = processorRef.pollAnalysisSlotLabelTyped (label);
    analysisOwnerReadBusy = status == Status::busy;
    const auto after = processorRef.analysisPresentationSource();
    if (!before.same (after))
    {
        clearAnalysisOwnerLabel();
        return {};
    }
    if (status == Status::ready) analysisLastPresentedSource = before;
    const auto view = analysisOwnerLabel.observe (before, status, liveInput,
        juce::Time::getMillisecondCounterHiRes(), label);
    if (view == Decision::unknown) return juce::String::fromUTF8 (u8"—");
    return view == Decision::empty ? juce::String() : analysisOwnerLabel.value();
}

hypha::analysis_presentation::Decision KirinHyphaEditor::analysisLineDecision (
    int mode, hypha::analysis_presentation::Source before, hypha::analysis_presentation::Status status, bool active)
{
    using namespace hypha::analysis_presentation;
    analysisLineReadBusy = status == Status::busy;
    const auto demand = processorRef.requestedAnalysisDemand();
    if (mode != analysisLineMode || demand != analysisLineDemand)
    {
        for (auto& gate : analysisLineGates) gate.clear();
        analysisLineMode = mode;
        analysisLineDemand = demand;
    }
    auto& gate = analysisLineGates[static_cast<size_t> (mode)];
    if (!before.same (processorRef.analysisPresentationSource()))
    {
        gate.clear();
        return Decision::empty;
    }
    if (status == Status::ready) analysisLastPresentedSource = before;
    return gate.observe (before, status, active, juce::Time::getMillisecondCounterHiRes(), 1);
}

bool KirinHyphaEditor::refreshAnalysisViews (
    bool alive, int signalState, bool recording,
    bool acknowledged, bool presetAvailable, int pairStatus)
{
    if (! analysisSurfaceShowing())
    {
        clearAnalysisOwnerLabel();
        return false;
    }

    const bool liveInput = signalState == KIRIN_SIGNAL_STATE_ACTIVE && processorRef.hasLiveInput();
    configureSharpnessAnalysis (pairStatus);

    const auto updateLed = [this, alive, signalState, recording,
                            acknowledged, presetAvailable]
    {
        led.setState (hypha::deriveLedState (
            alive, signalState, recording, acknowledged, presetAvailable));
    };
    if (hypha::analysis_navigation::drumEntryInRelease && analysisPage == AnalysisPage::attack)
    {
        refreshDrumSnapshots (liveInput);
        updateLed();
        return true;
    }

    const auto ownerNames = refreshAnalysisOwnerLabel (liveInput);
    if (analysisPage == AnalysisPage::spectrum)
    {
        // The host bus layout is available before any measurement, including stopped FREQ.
        spectrumView.setInputLayoutChannels (processorRef.getTotalNumInputChannels());
        spectrumView.setGuideFrequencyOverlay (hypha::guide_frequency::fromGuidePresentation (
            processorRef.guidePresentationSnapshot()));
        spectrumView.setAnalysisOwnerNames (ownerNames);
        spectrumView.setAverageChoice (processorRef.spectrumAverage.get());
        spectrumView.setDisplaySettings (processorRef.displaySettings.get());
        const auto authority = processorRef.restoreOrPairTicket();
        const auto format = processorRef.watchViewEngineGeneration();
        const auto engine = processorRef.analysisDisplayGeneration();
        const auto sameSource = [&] {
            return authority == processorRef.restoreOrPairTicket() && format == processorRef.watchViewEngineGeneration()
                && engine == processorRef.analysisDisplayGeneration();
        };
        // A same-format re-prepare keeps the curves (`format` only rejects a read that crossed it):
        // a new engine, a restore or another pair is what ends their history.
        if (spectrumAuthorityTicket != authority || spectrumEngineGeneration != engine)
        {
            spectrumView.clearSnapshot();
            spectrumAuthorityTicket = authority; spectrumEngineGeneration = engine;
        }
        spectrumView.setSignalActive (liveInput);
        spectrumView.setPairingLoopBlock (processorRef.analysisPairingLoopBlock());
        const auto selection = processorRef.spectrumDisplaySelection();
        const bool psb = spectrumView.isPsbObservation();
        const bool canShare = spectrumView.isShowing() && ! informationBlockedByBlind();
        // A host restore can change the processor selection without any button callback.
        observatoryView.setDeltaTargetEnabled (psb || selection != KIRIN_SPECTRUM_SELECTION_MID_SIDE);
        if (! psb) spectrumView.setDisplaySelection (selection);
        using namespace hypha::analysis_presentation;
        bool freshForWatch = false;
        if (psb)
        {
            KirinPsbView frame {};
            const auto stamp = processorRef.analysisPresentationSource();
            KirinAbsoluteHandoff timing {};
            const auto status = processorRef.pollPsbTyped (frame, timing);
            const auto decision = analysisLineDecision (0, stamp, status, liveInput);
            if (decision == Decision::current && sameSource())
            {
                hypha::absolute_run::present (spectrumView, frame, timing, juce::Time::getMillisecondCounterHiRes());
                freshForWatch = true;
                const auto shown = canShare && spectrumView.canSharePsbDelta();
                processorRef.stageWatchPsb (watchWindowId, shown ? &frame : nullptr, false, authority, format);
            }
            else if (decision != Decision::held || !sameSource())
            {
                spectrumView.clearSnapshot();
                if (status != Status::busy && sameSource())
                    processorRef.stageWatchPsb (watchWindowId, nullptr, false, authority, format);
            }
        }
        else
        {
            if (selection == KIRIN_SPECTRUM_SELECTION_MID_SIDE)
            {
                KirinMidSideSpectrumView frame {};
                uint64_t continuity = 0;
                const auto stamp = processorRef.analysisPresentationSource();
                const auto status = processorRef.pollMidSideSpectrumTyped (frame, continuity, watchWindowId);
                const auto decision = analysisLineDecision (1, stamp, status, liveInput);
                if (decision == Decision::current && sameSource())
                { spectrumView.setMidSideSnapshot (frame, continuity); freshForWatch = true; }
                else if (decision != Decision::held || !sameSource()) spectrumView.clearSnapshot();
            }
            else
            {
                KirinSpectrumBatch batch {};
                uint64_t postContinuity = 0, deltaContinuity = 0;
                const bool canShareDelta = canShare && observatoryView.target() == hypha::observatory::ObservationTarget::delta;
                const auto stamp = processorRef.analysisPresentationSource();
                const auto status = processorRef.pollSpectrumBatchTyped (batch, postContinuity, deltaContinuity, watchWindowId, canShareDelta);
                const auto decision = analysisLineDecision (2, stamp, status, liveInput);
                if (decision == Decision::current && sameSource())
                { spectrumView.setBatch (batch, postContinuity, deltaContinuity); freshForWatch = true; }
                else if (decision != Decision::held || !sameSource()) spectrumView.clearSnapshot();
            }
        }
        spectrumView.presentationTick(); // Acquire first; VBlank advances between source polls.
        if (watchWindowId != 0 && freshForWatch)
        {
            KirinWatchSpectrumMarksV1 marks {};
            KirinWatchSpectrumLowPeaksV1 lowPeaks {};
            const bool shown = canShare && spectrumView.captureWatchMarks (marks);
            const bool lowShown = canShare && spectrumView.captureWatchLowPeaks (lowPeaks);
            processorRef.stageSpectrumWatchMarks (watchWindowId, shown ? &marks : nullptr,
                                                 lowShown ? &lowPeaks : nullptr, authority, format);
        }
    }
    else if (analysisPage == AnalysisPage::perceptual || analysisPage == AnalysisPage::absolute)
    {
        const auto authority = processorRef.restoreOrPairTicket();
        const auto format = processorRef.watchViewEngineGeneration();
        const auto engine = processorRef.analysisDisplayGeneration();
        using hypha::time_presentation::FrameSource;
        const FrameSource polledSource { authority, format, engine };
        if (sharpAuthorityTicket != authority || sharpEngineGeneration != engine)
        {
            perceptualView.clearSnapshot();
            absoluteView.clearSnapshot();
            sharpAuthorityTicket = authority;
            sharpEngineGeneration = engine;
        }
        const auto sameSource = [&] {
            return polledSource.matches ({ processorRef.restoreOrPairTicket(),
                processorRef.watchViewEngineGeneration(), processorRef.analysisDisplayGeneration() });
        };
        const bool livePage = analysisPage == AnalysisPage::absolute;
        if (livePage || sharpnessUsesAbsolute)
        {
            absoluteView.setSignalActive (liveInput);
            absoluteView.setAnalysisOwnerNames (ownerNames);
            KirinAbsoluteBatch batch {};
            using namespace hypha::analysis_presentation;
            const auto stamp = processorRef.analysisPresentationSource();
            KirinAbsoluteHandoff timing {};
            const bool shareSharp = ! livePage && absoluteView.isShowing() && liveInput && ! informationBlockedByBlind();
            const auto status = processorRef.pollAbsoluteBatchTyped (batch, timing, shareSharp ? watchWindowId : 0);
            const auto decision = analysisLineDecision (3, stamp, status, liveInput);
            const bool received = decision == Decision::current && sameSource();
            if (received) hypha::absolute_run::present (absoluteView, batch, timing, juce::Time::getMillisecondCounterHiRes());
            else if (decision != Decision::held || !sameSource()) absoluteView.clearSnapshot();
            if (decision == Decision::held)
                absoluteView.presentationTickAt (juce::Time::getMillisecondCounterHiRes());
            const bool visible = received && absoluteView.isShowing() && liveInput && !informationBlockedByBlind();
            const auto* shown = visible ? absoluteView.displayedSharp() : nullptr;
            if (!livePage && status != Status::busy && sameSource())
                processorRef.stageWatchSharp (watchWindowId, nullptr, shown, nullptr, false, authority, format,
                                              shown ? absoluteView.displayedRun() : visible ? absoluteView.heldRun() : 0,
                                              shown && absoluteView.displayedRun() == batch.reserved ? timing : KirinAbsoluteHandoff {});
        }
        else
        {
            perceptualView.setSignalActive (liveInput);
            perceptualView.setAnalysisOwnerNames (ownerNames);
            perceptualView.setPairingLoopBlock (processorRef.analysisPairingLoopBlock());
            perceptualView.presentationTick();
            KirinPerceptualBatch batch {};
            using namespace hypha::analysis_presentation;
            const auto stamp = processorRef.analysisPresentationSource();
            const auto status = processorRef.pollPerceptualBatchTyped (batch);
            const auto decision = analysisLineDecision (4, stamp, status, liveInput);
            const bool received = decision == Decision::current && sameSource();
            if (received) perceptualView.setBatch (batch);
            else if (decision != Decision::held || !sameSource()) perceptualView.clearSnapshot();
            const auto* shown = received && perceptualView.isShowing() && liveInput && !informationBlockedByBlind()
                ? perceptualView.displayedSharp() : nullptr;
            if (status != Status::busy && sameSource())
                processorRef.stageWatchSharp (watchWindowId, shown, nullptr, nullptr, false, authority, format);
        }
    }
    updateLed();
    return true;
}
#endif
