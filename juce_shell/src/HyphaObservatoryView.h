#pragma once
#include "HyphaReadoutReasons.h"
#include "HyphaMeasurePainter.h"
#include "HyphaKirinPopupMenu.h"
#include "HyphaObservationEquality.h"
#include "HyphaLevelReadout.h"
#include "HyphaSessionPresentation.h"
#include <functional>
#include <optional>
#include <vector>
#include "kirin_hypha_level_snapshot.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "HyphaCaptureContract.h"
#include "HyphaCaptureNow.h"
#include "HyphaLiveCompareFooter.h"
#include "HyphaLevelMetricContract.h"
#include "HyphaMeterContext.h"
#include "HyphaInformationButton.h"
#include "HyphaObservatoryContract.h"
#include "HyphaObservationPageContract.h"
#include "HyphaObservatoryPresentation.h"
#include "HyphaObservatoryWorld.h"
#include "HyphaRunSummary.h"
#include "HyphaTheme.h"
#include "HyphaWidgets.h"
#include "HyphaUnavailableReason.h"
#include "HyphaVuCalibrationControl.h"
#include "HyphaVuNeedleAnimator.h"
#include "measure/CurrentFormatNoticePriority.h"
#include "measure/AutoResponseHero.h"
#include "measure/SignalPlanEditAvailability.h"
#include "HyphaVuLayerCache.h"
#include "HyphaLuFace.h"
#include "HyphaMetricFaceState.h"
#include "HyphaObservatoryButton.h"
#include "HyphaW5LevelPresentation.h"
#include "HyphaMonoSumHistory.h"
#include "HyphaSpaceLiveDisplay.h"
#include "HyphaHistoryInspection.h"
#include "HyphaChainActionPainter.h"
#include "HyphaTimeSnapshotPresentation.h"
#include "HyphaLevelSplitHandle.h"
#include "kirin_hypha_navigation_snapshot_ffi.h"
#include "HyphaMeasurePreGuided.h"
namespace hypha::observatory {
class View final : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit View (Role roleIn, std::shared_ptr<const metric_face::MetricChassisPair> candidateChassis = {}, metric_face::Selection::ChassisProvider chassisProvider = nullptr);
    void requestHybridVuToggle();
    std::function<void()> onBodyLayoutChanged;
    std::function<void (Domain)> onDomainChange;
    std::function<void (ObservationTarget)> onTargetChange;
    std::function<void (TimeRange)> onTimeRangeChange;
    std::function<void (SizePreset)> onSizeChange;
    std::function<void (bool)> onLoudnessChange;
    std::function<void (meter_context::MeterContext)> onContextChange;
    std::function<void (meter_context::ScaleMode)> onScaleChange;
    std::function<void()> onReset;
    std::function<void()> onCapture;
    std::function<void()> onInformation;
    std::function<void()> onLocalBlind;
    std::function<void()> onLiveCompareStart, onCandidateCompare;
    std::function<void (bool pre)> onLiveCompareSelect;
    std::function<void()> onLiveCompareMatch;
    std::function<void()> onLiveCompareEnd;
    std::function<void()> onLiveCompareReturn;
    std::function<void()> onDomainMenu;
    std::function<void()> onSizeMenu;
    std::function<void()> onOperationsMenu;
    std::function<void()> onStop;
    std::function<void()> onTimeRangeMenu;
    std::function<void()> onGuideDetails;
    std::function<void()> onFeedbackDetails;
    std::function<void (const juce::String&)> onActionNotice, onActionRefusal; void refuseAction (const juce::String& why) { if (auto& say = onActionRefusal ? onActionRefusal : onActionNotice) say (why); }
    std::function<void (const juce::String&, bool)> onAutomaticNotice; // why the view changed by itself; false withdraws it
    std::function<void (bool)> onHybridVuChange;
    std::function<void()> onVuCalibrationMenu; std::function<hybrid_vu::LiveReading()> onVuLiveReading; // physical needle state; independent of published meter values
    std::function<void()> onClearPeakClipHolds;
    std::function<void (bool)> onRecordBodyOwnershipChange;
    juce::Component& informationAnchor() noexcept { return informationButton; }
    juce::Component& domainMenuAnchor() noexcept { return domainCycleButton; }
    juce::Component& sizeMenuAnchor() noexcept { return sizeButton; }
    juce::Component& operationsMenuAnchor() noexcept { return operationsButton; }
    juce::Component& guideDetailsAnchor() noexcept { return guideButton; }
    juce::Component& feedbackDetailsAnchor() noexcept { return statusButton; }
    void setDomain (Domain);
    Domain domain() const noexcept { return selectedDomain; }
    void setSurroundMeasurementOnly (bool enabled); void setCandidateMeasurementIsolated (bool isolated);
    void setMeasurementFormatHeld (bool held, bool byRecord = true)
    {
        if (measurementFormatHeld == held && formatHeldByRecord == byRecord) return;
        measurementFormatHeld = held; formatHeldByRecord = byRecord;
        repaint (sessionArea);
    }
    bool surroundMeasurementOnlyForTest() const noexcept
    {
        return measurementOnlySurround;
    }
    juce::String footerStatusForTest() const { return footerStatusText(); }
    // WAITING, BYPASSED and the like; shown by the status strip where the footer folds.
    // The folded strip at 100% and 125% carries only the short states (WAITING, BYPASSED,
    // FORMAT HELD, 5.1 MEASURE); LIVE and HOLD are read in the footer rail at 150% and above.
    juce::String footerStatus() const
    {
        const auto state = footerStatusText();
        return state == "LIVE" || state == "HOLD" ? juce::String() : state;
    }
    // A state the user must act on; it stays visible where the strip is otherwise kept quiet (100% Reference).
    bool footerStatusNeedsAction() const
    {
        const auto state = footerStatusText();
        return state == "BYPASSED" || state == "FORMAT HELD / STOP RECORD" || state == "Final measurement unavailable";
    }
    bool frequencyControlVisibleForTest() const noexcept
    {
        return frequencyButton.isVisible();
    }
    bool spaceControlVisibleForTest() const noexcept
    {
        return spaceButton.isVisible();
    }
    bool referenceControlVisibleForTest() const noexcept
    {
        return referenceButton.isVisible();
    }
    ExperienceFamily experienceFamily() const noexcept
    {
        return observatory::experienceFamily (currentPreset());
    }
    bool fullCockpit() const noexcept
    {
        return isFullDensity (currentPreset().density);
    }
    bool inspectionCockpit() const noexcept
    {
        return currentPreset().density == Density::inspection;
    }
    PresentationContract presentation() const noexcept
    {
        return presentationContract (currentPreset());
    }
    presentation::Context presentationContext() const noexcept
    {
        return presentation::forOutput (getWidth(), getHeight(), presentationOutput);
    }
    void setTarget (ObservationTarget);
    void setDeltaTargetEnabled (bool enabled);
    bool deltaTargetEnabledForTest() const noexcept { return deltaTargetEnabled; }
    bool deltaTargetControlEnabledForTest() const noexcept
    { return fullCockpit() ? deltaButton.isEnabled() : targetButton.isEnabled(); }
    ObservationTarget target() const noexcept
    {
        return capabilities().target;
    }
    ObservationTarget preferredTarget() const noexcept { return selectedTarget; }
    PageCapabilities capabilities() const noexcept
    { return pageCapabilities (role, selectedDomain, analysisPage, selectedTarget, attackPaired); }
    void setAnalysisPage (analysis_navigation::Page);
    void setAttackPaired (bool);
    juce::String faultBlock() const { return measureBlockCode(); }
    bool faultMeasurementVisible() const { return ! measureDisclosureBlocked && (autoPresented() || measureResponsePresented()); }
    std::optional<unsigned> faultEndCause() const; bool faultPairReady() const { return faultMeasurementVisible() && signalReady; }
    void setFeedback (juce::String text); void refreshFeedbackLanguage();
    void setCompactReferenceNotices (bool enabled);
    int timeControlsHeight() const noexcept;
    // 100% is view-only: the history range and the loudness scale are chosen at 125% and above.
    bool timeControlsShown() const noexcept
    {
        return ! captureFrame && currentPreset().density != Density::compact;
    }
    void setTimeRange (TimeRange);
    TimeRange selectedTimeRange() const noexcept { return timeRange; }
    void setLevelNumericInterval (double ms) { levelReadout.setInterval (ms); }
    void setMeterSnapshot (const KirinMeterSession&, bool available);
    bool setTimeSnapshot (const KirinTimeSnapshotV2&, std::vector<KirinTimeHistoryEntryV2>,
                          std::vector<KirinTimeHistoryEntryV2>, double, double, bool, std::uint8_t hostCycle = 0);
    void advanceTimePresentation (double nowMs);
    juce::Rectangle<int> spaceTraceBounds() const;
    void setSpaceLiveTap (space_live::LiveTap* tap) { spaceLive.setSource (tap); }
    void refreshSpaceVisibility() { spaceLive.refreshVisibility(); }
    bool spacePresentationBusyForCapture() const noexcept { return spaceLive.busyForCapture(); }
    bool sessionPresentationBusyForCapture() const noexcept { return sessionBusyForCapture; }
    void retireTimePresentation (bool localSourceChanged);
    const time_snapshot::Presentation& acceptedTimePresentation() const noexcept { return timePresentation; }
    double meterSampleRateForSnapshot() const noexcept { return frameAvailable ? observatoryFrame.meter.sample_rate : 0.0; }
    void setSessionCoverage (const KirinMeterSessionV2&);
    std::function<bool()> onStoppedMaximumHost; // message-thread provider; absent is unknown
    void refreshStoppedMaximumHost();
    bool retainSessionPoll (const KirinObservatoryFrame*, const KirinMeterSessionV2*,
                            unsigned status, bool packetReady, double nowMs);
    void invalidateSessionPresentation();
    const std::vector<KirinMeterHistoryEntry>& sessionHistoryForTest() const noexcept { return history; }
    const KirinWatchDisplay& sessionWatchForTest() const noexcept { return watchDisplay; }
    const KirinMeterSession& cumulativeMeterForDisplay() const noexcept;
    bool sessionSummaryPending() const noexcept;
    bool settledPausedCoverage() const noexcept;
    juce::String sessionSummaryScope() const;
    bool stoppedSessionProofMatches() const;
    bool stoppedLoudnessCoverage() const;
    std::optional<double> stoppedMaximumCoverage() const;
    juce::String sessionMaximumBoundText (const KirinMeterSession* displayed = nullptr) const;
    capture::PresentationStamp capturePresentationStamp() const noexcept;
    void setDeltaSnapshot (const KirinDelta&, bool available);
    void setObservatoryFrame (const KirinObservatoryFrame&, bool available);
    bool w5LevelVisible() const noexcept; void setW5Level (const KirinObservatoryFrame&, const KirinW5LevelDelta*);
    void expireW5Level();
    const KirinObservatoryFrame& frameForPoll() const noexcept { return observatoryFrame; }
    void setLevelObservation (const KirinLevelSnapshot*, std::vector<KirinMeterHistoryEntry>,
                              const KirinChainPoint*, const KirinObservatoryFrame* fallback = nullptr);
    std::uint64_t levelChainRevision (bool latestOnly) const noexcept;
    void setRecordDisplay (const KirinRecordDisplay&, bool available);
    bool setWatchDisplay (const KirinWatchDisplay&, bool available);
    void setChainObservation (const KirinChainSnapshot&, const KirinChainPoint*);
    void clearChainObservation();
    void setShortTermLoudness (bool);
    bool shortTermLoudness() const noexcept { return selectedShortTermLoudness; }
    bool setHostRecording (bool recording);
    bool setHybridVuOnRecordEnabled (bool enabled);
    bool dismissHybridVuForCurrentRecording();
    bool setManualHybridVuVisible (bool visible);
    void setVuCalibration (int value, bool choiceAvailable = true);
    int vuCalibration() const noexcept { return vuCalibrationControl.referenceDbfs(); }
    juce::Component& vuCalibrationAnchor() noexcept { return vuCalibrationControl; }
    hybrid_vu::LuFace& lu() noexcept { return luFace; }
    const hybrid_vu::LuFace& lu() const noexcept { return luFace; }
    void setMetricFace (metric_needle::Face); metric_needle::Face metricFaceSelection() const noexcept { return metricSelection.face; }
    bool setMetricFrame (const metric_needle::Frame&); void setPreSharpAvailable (bool);
    bool metricFaceActive() const noexcept;
    const metric_needle::Frame& displayedMetric() const noexcept { return metricSelection.frames.current(); }
    std::function<void (metric_needle::Face)> onMetricFaceChoice;
    bool luFaceShown() const noexcept { return hybridVuVisible() && luFace.active(); }
    bool manualHybridVuVisible() const noexcept { return manualHybridVuSelected; }
    bool hybridVuShownByRecording() const noexcept
    {
        return ! measurementOnlySurround && ! manualHybridVuSelected
            && recordingHybridVuRequested() && ! captureFrame;
    }
    bool footerControlsInUse() const noexcept { return stopButton.isVisible() || liveCompareState.active; } // keep them in view
    bool hybridVuVisible() const noexcept
    {
        return ! measurementOnlySurround
            && (manualHybridVuSelected || recordingHybridVuRequested())
            && ! captureFrame && ! recordDisplayShowing();
    }
    bool recordBodyActive() const noexcept { return recordDisplayShowing(); }
    bool recordDisplayShowingForTest() const noexcept { return recordBodyActive(); }
    void setCompactMaximum (bool);
    bool compactMaximum() const noexcept { return compactShowsMaximum; }
    void setMeterContext (meter_context::MeterContext); void setMeterMaterial (meter_material::Material);
    meter_material::Material meterMaterial() const noexcept { return meterFinish; }
    meter_context::MeterContext meterContext() const noexcept { return selectedMeterContext; }
    void setScaleMode (meter_context::ScaleMode);
    meter_context::ScaleMode scaleMode() const noexcept { return selectedScaleMode; }
    void setExternalAnalysisBodyActive (bool);
    #include "HyphaObservatoryRun.h"
    void setReferenceOwned (bool owned)
    {
        referenceOwned = owned;
        unavailable::set (referenceButton, role == Role::post, "Available in POST");
        referenceButton.setTitle (owned ? "Reference" : "Reference - About Kirin OS");
        referenceButton.setDescription (owned ? "Open Reference audition"
                                             : "Open Kirin OS information and connection help");
        referenceButton.setTooltip (referenceButton.getDescription());
        repaint();
    }
    bool isReferenceOwned() const noexcept { return referenceOwned; }
    void setConnection (juce::String text, juce::Colour colour, ConnectionState state);
    void setExternalConnectionLabelVisible (bool visible);
    void setJungleAppearance (bool enabled)
    {
        if (jungleAppearance == enabled) return;
        jungleAppearance = enabled;
        repaint();
    }
    bool jungleAppearanceEnabled() const noexcept { return jungleAppearance; }
    bool jungleAppearanceEnabledForTest() const noexcept { return jungleAppearanceEnabled(); }
    ConnectionState connection() const noexcept { return connectionState; }
    void setGuide (juce::String primary, juce::String detail, bool emphasized);
    void clearGuide();
    void setHistory (std::vector<KirinMeterHistoryEntry> entries); void observeLatestHistoryEntry (const KirinMeterHistoryEntry&) noexcept;
    // The editor may render a physical preset through a scaled logical viewport. This affects
    // only the size label/cycle identity; measurement and shell layout keep using local bounds.
    void setDisplayedEditorSize (int width, int height);
    void setNoteAvailability (bool osOwned, bool recording);
    void setRecordActive (bool active);
    bool localBlindEntryAvailable() const noexcept { return localBlindEntryEnabled; }
    bool localBlindDirectEntryVisible() const noexcept { return localBlindButton.isVisible(); }
    juce::Component& timeRangeMenuAnchor() noexcept { return timeRangeMenuButton; }
    const juce::String& feedback() const noexcept { return feedbackText; }
    void setChainReadout (juce::String text, bool caution); // POST footer, empty when off
    bool chainReadoutShownForTest() const noexcept { return chainReadoutShown; }
    const juce::String& chainReadoutForTest() const noexcept { return chainReadoutText; }
    void setLocalBlindEntryEnabled (bool enabled)
    {
        if (localBlindEntryEnabled == enabled) return;
        localBlindEntryEnabled = enabled;
        resized();
    }
    juce::Component& candidateAnchor() noexcept { return candidateCompareButton; }
    void setLiveCompareFooter (const LiveCompareFooter&);
    const LiveCompareFooter& liveCompareFooter() const noexcept { return liveCompareState; }
    juce::Component& liveMatchAnchor() noexcept { return liveMatchButton; }
    struct HistoryRequest
    {
        uint8_t resolution = KIRIN_METER_HISTORY_10_HZ;
        size_t maxEntries = 300;
        size_t maxOutputEntries = 300;
        const char* label = "30 s";
    };
    HistoryRequest historyRequest() const noexcept;
    juce::Image createCaptureImage (int pixelWidth, int pixelHeight,
                                    bool includeGuide = false,
                                    juce::String capturedAt = {},
                                    juce::String productVersion = {},
                                    capture::DisplayMetadata metadata = {},
                                    const std::vector<KirinMeterHistoryEntry>* historySnapshot = nullptr) const;
    juce::Rectangle<int> captureBodyBounds (int pixelWidth, int pixelHeight,
                                            bool includeGuide = false) const;
    juce::Rectangle<int> bodyBounds() const noexcept { return bodyArea; }
    void setFoldedLevelNoticeHeight (int height); juce::Rectangle<int> levelMeterBounds() const noexcept; // ViewState.cpp
#include "HyphaObservatoryLayoutAccessors.h"
    std::uint64_t captureHistoryEndpoint() const noexcept
    {
        return frameAvailable ? observatoryFrame.meter.observed_frames : 0u;
    }
    bool bodyOwnedByExternalAnalysis() const noexcept
    {
        return ! measurementOnlySurround && role == Role::post
            && (selectedDomain == Domain::frequency || selectedDomain == Domain::reference);
    }
    juce::String getTooltip() override;
    juce::String metricHelpAt (juce::Point<int>) const;
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    std::uint64_t recordInvalidationsForTest() const noexcept { return recordBodyInvalidations; }
    std::uint64_t footerInvalidationsForTest() const noexcept { return footerInvalidations; }
    bool historyHeldForTest() const noexcept { return levelInspection.held(); }
    juce::Rectangle<int> levelHistoryBoundsForTest() const noexcept { return levelHistoryArea; }  level_split::Handle levelSplit; // 数字と図の割合
    void setVuFrameTestMode (bool); void tickVuForTest (double); double vuPositionForTest (int) const;
private:
    time_snapshot::Presentation timePresentation;
    session_presentation::Gate sessionPresentation;
    bool sessionBusyForCapture = false; // export admission only; numeric/needle presentation unchanged
    KirinMeterSessionV2 sessionCoverage {};
    bool haveSessionCoverage = false;
    bool lastStoppedMaximumHostForPaint = false;
    void cycleDomain();
    void cycleTimeRange();
    void cycleSize();
    void initializeVuCalibrationControl();
    void updateVuVisibility(); void refreshVuTargets();
    void paintHybridVu (juce::Graphics&);
    bool recordingHybridVuRequested() const noexcept
    {
        return hostRecording && hybridVuOnRecordEnabled && ! liveCompareState.active && ! hybridVuDismissedForCurrentRecording;
    }
    void updateControls();
    SizePreset currentPreset() const noexcept;
    GuidePresence guidePresence() const noexcept;
    #include "HyphaObservatoryViewFooterDecls.h"
    void paintLevel (juce::Graphics&, juce::Rectangle<int>, bool includeChannelStrips = true);
    void paintLevelWithHistory (juce::Graphics&, juce::Rectangle<int>);
    void paintRecordDisplay (juce::Graphics&, juce::Rectangle<int>);
    void paintChannelStrips (juce::Graphics&, juce::Rectangle<int>, bool readouts = true);
    void paintTime (juce::Graphics&, juce::Rectangle<int>);
    void refreshLevelHistoryHover();
    const KirinMeterSession* levelHistoryMeter() const noexcept;
    void initializeLevelHistoryControls();
    void layoutLevelHistoryControls();
    void updateLevelHistoryControls();
    void selectLevelHistoryEvent (int direction);
    void resumeLevelHistory();
    juce::Rectangle<int> levelHistoryBounds (juce::Rectangle<int>) const;
    juce::Rectangle<int> metricHelpArea (juce::Rectangle<int>, level_metrics::Metric);
    struct MetricHelpRegion { juce::Rectangle<int> bounds; level_metrics::Metric metric; };
    std::array<MetricHelpRegion, 8> metricHelpRegions {};
    std::size_t metricHelpCount = 0;
    readout_reason::Regions readoutReasons;
    observatory_world::State worldState() const noexcept;
    bool currentFactsAvailable() const noexcept; bool levelStopped() const noexcept { return frameAvailable && observatoryFrame.meter.state != KIRIN_METER_SESSION_EMPTY && (! currentFactsAvailable() || observatoryFrame.meter_stalled != 0u); }
    bool cumulativeFactsAvailable() const noexcept; bool deltaFactsAvailable() const noexcept;
    bool levelHistoryFactsAvailable() const noexcept; // the measured past of the chosen pair, not only its present
    bool recordDisplayShowing() const noexcept;
    Role role;
    void configureHeaderSelectors();
    void chooseMeterContext (meter_context::MeterContext);
    Domain lastMeasurementDomain = Domain::level;
    Domain selectedDomain = Domain::level;
    ObservationTarget selectedTarget = ObservationTarget::absolute;
    TimeRange timeRange = TimeRange::seconds30;
    KirinObservatoryFrame observatoryFrame {}; W5LevelPresentation w5Level;
    level_readout::Display levelReadout, vuNumericReadout;
    mono_sum_history::History monoSumHistory;
    space_live::Display spaceLive { *this, [this] { repaint (spaceTraceBounds()); } };
    bool frameAvailable = false;
    KirinRecordDisplay recordDisplay {};
    bool recordDisplayAvailable = false;
    KirinWatchDisplay watchDisplay {};
    bool watchDisplayAvailable = false;
    KirinChainSnapshot chainSnapshot {};
    std::vector<KirinChainPoint> chainPoints;
    bool chainSnapshotAvailable = false;
    chain_action::GeometryCache chainGeometry;
    bool selectedShortTermLoudness = false;
    bool hostRecording = false;
    bool hybridVuOnRecordEnabled = true;
    bool hybridVuDismissedForCurrentRecording = false;
    bool manualHybridVuSelected = false, vuFrameTestMode = false; float vuRepaintPositions[2] {}; meter_material::Material vuPaintMaterial = meter_material::Material::glass;
    std::unique_ptr<hybrid_vu::NeedleAnimator> vuAnimator;
    hybrid_vu::LayerCache vuLayerCache;
    bool compactShowsMaximum = false;
    meter_context::MeterContext selectedMeterContext = meter_context::defaultContext;
    meter_context::ScaleMode selectedScaleMode = meter_context::defaultScale;
    bool externalAnalysisBodyActive = false;
    analysis_navigation::Page analysisPage = analysis_navigation::Page::meters;
    bool attackPaired = false;
    bool deltaTargetEnabled = true;
    juce::String feedbackText, rawFeedbackText;
    bool compactReferenceNotices = false;
    bool referenceOwned = false;
    bool localBlindEntryEnabled = false;
    LiveCompareFooter liveCompareState;
    bool measurementOnlySurround = false;
    bool measurementFormatHeld = false, formatHeldByRecord = true;
    bool recordActive = false;
    juce::String connectionText;
    juce::Colour connectionColour = COL_MUTED;
    ConnectionState connectionState = ConnectionState::unpaired;
    bool externalConnectionLabelVisible = false;
    juce::String guidePrimary;
    juce::String guideDetail;
    bool guideEmphasized = false;
    bool captureFrame = false;
    bool jungleAppearance = false; meter_material::Material meterFinish = meter_material::Material::glass;
    presentation::OutputTarget presentationOutput = presentation::OutputTarget::editor;
    juce::String captureTimestamp;
    juce::String captureVersion;
    capture::DisplayMetadata captureMetadata;
    std::vector<KirinMeterHistoryEntry> history; capture_history::LiveReadout nowReadout;
    juce::Rectangle<int> bodyArea, liveNowArea; int footerTaken = 0; // the LISTEN line; what notices took
    juce::Rectangle<int> connectionArea;
    juce::Rectangle<int> guideArea;
    juce::Rectangle<int> sessionArea, footerArea;
    juce::Rectangle<int> statusStrip;
    bool statusStripOverBody = false; int foldedLevelNoticeHeight = 0;
    juce::String chainReadoutText; bool chainReadoutCaution = false, chainReadoutShown = false;
    juce::Rectangle<int> levelHistoryArea, timeHistoryArea; // where each history was last painted
    std::optional<juce::Point<float>> levelHistoryPointer;
    std::optional<std::size_t> hoveredLevelHistoryIndex;
    history_inspection::Selection levelInspection;
    std::uint64_t recordBodyInvalidations = 0, footerInvalidations = 0;
    Button previousPeakButton { "< TP", false };
    Button nextPeakButton { "TP >", false };
    Button historyLiveButton { "LIVE", false };
    Button historyCopyButton { "COPY", false };
    observatory_world::Backdrop background;
    int displayedEditorWidth = 0;
    juce::String displayedSizeLabel;
    Button levelButton { "LEVEL", true }, timeButton { "TIME", true },
           frequencyButton { "FREQ", true }, spaceButton { "SPACE", true };
    #include "HyphaObservatoryMeasure.h"
    Button referenceButton { "REFERENCE", false };
    Button domainCycleButton { {}, true };
    Button targetButton { {}, false };
    Button deltaButton { hypha::delta(), false };
    Button timeRangeButton { {}, false };
    Button timeRangeMenuButton { {}, false, Button::Mark::menuArrow };
    Button compactLoudnessButton { {}, false };
    Button compactRangeButton { {}, false };
    Button trackButton { "TRACK", false }, twoMixButton { "2MIX", false };
    Button scaleButton { {}, false };
    Button sizeButton { {}, false };
    Button operationsButton { "MENU", false };
    Button stopButton { "STOP", false };
    Button guideButton { {}, false };
    Button statusButton { {}, true, Button::Mark::footerNotice };
    Button hybridVuButton { "VU", false };
    vu_calibration::Control vuCalibrationControl;
    hybrid_vu::LuFace luFace { *this }; metric_face::Selection metricSelection;
    Button clearPeakClipButton { "CLEAR", false };
    Button resetButton { "RESET", false };
    Button noteButton { "NOTE", false };
    Button captureButton { "CAPTURE", false };
    Button localBlindButton { "BLIND", false };
    Button candidateCompareButton { "A/B", false };
    Button liveCompareButton { "LISTEN", false };
    Button livePreButton { "PRE", false };
    Button livePostButton { "POST", false };
    Button liveMatchButton { "MATCH", false };
    Button liveEndButton { "END", false };
    Button liveReturnButton { "RETURN", false };
    InformationButton informationButton;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (View)
};
}
