#pragma once
#include "measure/AutoCurrentItemViewPoll.h"
#include "PreparedFormat.h"
#include "HyphaWatchWindows.h"
#include "HyphaMetricNeedle.h"
#include "HyphaMetricSharedZero.h"
#include "HyphaSharedZeroReader.h"
#include "HyphaMetricChainDemand.h"
#include "kirin_hypha_pre_sharp.h"
#include "kirin_hypha_reference_live_metrics.h"
#include "HyphaSpectrumAverage.h"
#include "HyphaLevelSplitPreference.h"
#include "HyphaDisplaySettings.h"
#include "HyphaAnalysisNavigation.h"
#include "HyphaPairPreview.h"
#include "AutomaticPairState.h"
#include "HyphaCaptureStateNotification.h"
#include "HostProcessClock.h"
#if defined (KIRIN_HYPHA_U07Q)
 #include "u07q/Controller.h"
#endif
#include "signal/ProductEndpoint.h"
#include "signal/ConfirmedBufferOfferScope.h"
#include "WindowsHostIdentityProbeCadence.h" // portable C++; used by the Windows processor timer only
#if JUCE_MAC && ! defined (KIRIN_HYPHA_U07Q)
 #include "signal/HostBuffer.h"
#endif
#include "local_blind/LocalBlindCaptureService.h"
#include "local_blind/LocalBlindProductSession.h"
#include "local_blind/LocalBlindAdmission.h"
#include "local_blind/PairCaptureBarrier.h"
#include "local_blind/VST3HostContext.h"
#include "local_blind/HostClockProbe.h"
#include "live_compare/LiveCompareProcessorState.h"
#include "kirin_hypha_display_ffi.h"
#include "kirin_hypha_chain_observation.h"
#include "kirin_hypha_level_snapshot.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "HyphaSignalStateContract.h"
#include "HyphaMeterContext.h"
#include "HyphaVuCalibrationPreference.h"
#include "HyphaLuSharedZero.h"
#include "HyphaVuLiveTap.h"
#include "HyphaSpaceLiveTap.h"
#include "HyphaAnalysisDemand.h"
#include "HyphaAnalysisPresentationGate.h"
#include "kirin_hypha_ffi.h" // C ABI to the Rust RT-measure engine (Phase 1 / B-052)
#if KIRIN_HYPHA_GUIDE_TRANSPORT
 #include "CaptureWorkAttachment.h"
 #include "pre_display/PreDisplayClock.h"
 #include "pre_display/PreDisplayController.h"
#endif
#include "reference_audition/ReferenceComparisonController.h"
#include "reference_audition/ReferenceLiveALevel.h"
#include "update/UpdateServiceOwner.h"
#include "app_compare/PostHelperRefControl.h"
#if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
 #include "app_compare/AppCompareRefOutput.h"
 #if (defined (__APPLE__) || defined (_WIN32))
  #include "app_compare/PostAppOutputWitness.h"
  #include "app_compare/PostAppOutputHold.h"
 #endif
#endif
namespace hypha::snapshots { class Source; }
namespace hypha { namespace measure_file { struct FrozenMeasureFile; } namespace measure_backup { class Worker; } }
namespace hypha::reference_ui { struct State; }
class LiveTimingFixtureAccess; // non-shipping synthetic-host / atomic-receipt fixture only
// Role-parameterized base for both the Kirin Hypha PRE and POST JUCE shells (B-070).
// All FFI wiring (create / set_license / push_samples / poll_result), the identity state
// chunk, the deferred enable (B-126: lock-free flag + non-RT Timer), and the R-12 read-only
// passthrough live here.
// The Role selects enable_pre_writes vs enable_post_writes and the display name; the two
// plugin targets differ solely by the Role passed in their createPluginFilter()
// (src/PluginMainPRE.cpp / src/PluginMainPOST.cpp). POST also exposes the pairing surface
// (B-072: set_pair_target / stop / is_recording) and the Δ readout (B-073:
// poll_delta + cached signal state); the editor uses those only for POST.
class KirinHyphaProcessorBase : public juce::AudioProcessor,
                                private juce::Timer,
                                private juce::AsyncUpdater
{
public:
    enum class Role { Pre, Post };
    explicit KirinHyphaProcessorBase (Role role);
    ~KirinHyphaProcessorBase() override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void hostComponentActivationChanged (bool active) override;
    void updateTrackProperties (const TrackProperties& properties) override;
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &nativeHostContext; }
    hypha::local_blind::HostContextFacts localBlindHostFacts() const
    {
        const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
        if (messageManager == nullptr || ! messageManager->isThisTheMessageThread()) return {};
        return nativeHostContext.context.readNonRealtime();
    }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
#if JUCE_DEBUG
    juce::StringArray localValidationFacts() const;
    bool startLocalBlindPdcValidation();
#endif
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
#include "PrecisionProcessorApi.h"
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;
    bool liveBlindStorageFailed() const noexcept { return blindStorageFailed.load (std::memory_order_acquire); }
    hypha::update::ServiceOwner& updateServicesForEditor() noexcept { return updateServiceOwner; }
    juce::AudioProcessorParameter* getBypassParameter() const override;
    // Editor (message thread) reads the latest RT result. Null handle / lock contention -> false.
    bool pollMeasureResult (KirinMeasureResult& out) const; bool pollWatchDisplay (KirinWatchDisplay& out) const;
    bool pollRecordDisplay (KirinRecordDisplay& out) const; bool pollMeterSession (KirinMeterSession& out) const;
    bool pollRecordWavBindingWaiting (bool& waiting) const;
    #include "WatchStageProcessorApi.h"
    bool pollLevelSnapshot (KirinLevelSnapshot& out,
                            std::vector<KirinMeterHistoryEntry>& history,
                            std::array<KirinChainPoint, KIRIN_CHAIN_CAPACITY>& chain,
                            size_t maxEntries, size_t maxOutputEntries,
                            std::uint64_t knownChainRevision, bool latestOnly) const;
    bool pollMeterHistory (uint8_t resolution,
                           std::vector<KirinMeterHistoryEntry>& out,
                           size_t maxEntries,
                           size_t maxOutputEntries) const;
    bool pollMeterDeltaHistory (uint8_t resolution,
                                std::vector<KirinMeterHistoryEntry>& out,
                                size_t maxEntries,
                                size_t maxOutputEntries) const;
    bool resetMeterSession();
    bool clearMeterPeakClipHolds();
    bool useShortTermLoudness() const
    {
        return persistShortTermLoudness.load (std::memory_order_acquire);
    }
    void setUseShortTermLoudness (bool shortTerm);
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    hypha::pre_display::DisplaySnapshot preDisplaySnapshot() const;
    hypha::pre_display::GuidePresentationSnapshot guidePresentationSnapshot() const;
    hypha::pre_display::ConnectionRequest pendingPreDisplayConnection() const;
    bool acceptPreDisplayConnection();
    hypha::pre_display::WorkReference connectedWorkReference() const;
    juce::String connectedWorkTitle() const;
    hypha::capture::WorkAttachmentSubmit attachCaptureToWork (
        const hypha::pre_display::WorkReference& expectedWork,
        juce::MemoryBlock pngBytes,
        hypha::capture::WorkAttachmentDescriptor descriptor);
    hypha::capture::WorkAttachmentResult takeCaptureWorkAttachmentResult();
#endif
    hypha::reference_audition::Snapshot referenceAuditionSnapshot() const;
    #include "ReferenceTargetProcessorApi.h"
    // --- B-072: POST pairing surface (used by the editor only when isPostRole()) ----------
    bool isPostRole() const { return role == Role::Post; }
    std::uint8_t measureViewState() const noexcept;
    std::uint64_t measureAbResponseToken() noexcept;
    bool pinMeasureAbResponse (std::uint64_t token, std::uint8_t slot) noexcept;
    std::uint8_t readMeasureAbResponse (KirinMeasureAbView&) const noexcept;
    #include "MeasureProcessorFileExports.h"
    std::uint8_t pollMeasureSound (KirinMeasureSoundView&, bool finish, bool& accepted) noexcept;
    hypha::analysis_presentation::Status pollMeasureSoundTyped (KirinMeasureSoundView&, bool finish, bool& accepted, std::uint8_t& state) noexcept;
    int  licenseCode() const { return cachedLicenseCode.load (std::memory_order_acquire); } // 0=Os 1=Sense 2=Unknown
    void refreshLicenseForUserAction();                 // editor open / pair menu only; no periodic disk polling
    bool isRecording() const;                          // FFI kirin_hypha_is_recording (Watch/Record toggle)
    juce::String pairName() const { return persistPairName; }
    juce::String pairDisplayName() const;
    bool setPairCandidate (const juce::String& instanceId, const juce::String& name);
    void clearPairCandidate();
    int pairStatus() const;                            // 0=Unpaired 1=Waiting 2=Paired
    juce::String pairedPreInstanceId() const;
    juce::String livePairHeadingName() const;
    struct PairWaitSnapshot { juce::String key; std::uint64_t ticket = 0; bool paired = false, stable = false; };
    PairWaitSnapshot pairWaitSnapshot() const;
    bool pairedPreLocator (juce::String& projectHash, juce::String& instanceId) const;
    bool localBlindPairBinding (hypha::local_blind::ExactPairBinding& out) const;
    #include "live_compare/LiveCompareProcessorApi.h"
    #include "OutputOwnershipProcessorApi.h"
    // Product-session admission is wrapper-specific. Unsupported/new wrappers fail closed until
    // exact-range project-clock and PDC proof has been recorded for that host format.
    bool localBlindProductSupported() const noexcept;
    bool stereoWorkflowsSupported() const noexcept;
    bool surroundMeasurementOnly() const noexcept;
    bool measurementFormatHeld() const noexcept
    { return formatChangeHeld.load (std::memory_order_acquire); }
    hypha::local_blind::ProductSessionView localBlindProductView() const;
    hypha::local_blind::CaptureAdmission localBlindCaptureAvailability() const;
    hypha::local_blind::CaptureAdmission requestLocalBlindProductCapture (hypha::meter_context::MeterContext);
    bool startLocalBlindProductTrial (bool approveLowerPost = false);
    bool startLocalBlindProductNamed (bool approveLowerPost = false); // INV-LC17
    bool startLocalBlindProductBlindFromNamed();
    bool selectLocalBlindProductStimulus (int stimulus);
    bool answerLocalBlindProductTrial (hypha::local_blind::TrialAnswer);
    bool revealLocalBlindProductTrial();
    void stopLocalBlindProductTrial();
    void cancelLocalBlindProductSession();
    hypha::local_blind::TrialReturnFacts requestLocalBlindNormalReturn();
    // Non-RT exact capture control and PRE result transport. None starts an audition.
    bool issueLocalBlindCaptureRequest (std::uint64_t captureGeneration,
                                        std::int64_t frames,
                                        hypha::local_blind::ExactCaptureRequest& out);
    hypha::local_blind::CaptureRequestPoll pollLocalBlindCaptureRequest (
        hypha::local_blind::ExactCaptureRequest& out) const;
    bool acknowledgeLocalBlindCaptureRequest (const std::string& requestId) const;
    bool localBlindCaptureIsArmed (const std::string& requestId) const;
    bool publishLocalBlindPreCapture (
        const hypha::local_blind::ExactCaptureRequest&,
        const hypha::local_blind::CaptureReceipt&, const std::vector<float>&,
        std::string& pcmSha256) const;
    bool publishLocalBlindPreFailure (
        const hypha::local_blind::ExactCaptureRequest&,
        hypha::local_blind::CaptureOwnerView) const;
    bool readLocalBlindPreCapture (
        const hypha::local_blind::ExactCaptureRequest&,
        hypha::local_blind::CaptureServiceHooks::ImportedPreCapture&) const;
    bool readLocalBlindPreFailure (
        const hypha::local_blind::ExactCaptureRequest&,
        hypha::local_blind::CaptureOwnerView&) const;
    bool acknowledgeLocalBlindPreCapture (
        const hypha::local_blind::ExactCaptureRequest&, const std::string& pcmSha256) const;
    bool localBlindPreCaptureWasConsumed (
        const hypha::local_blind::ExactCaptureRequest&, const std::string& pcmSha256) const;
    void retireLocalBlindPreCapture (const hypha::local_blind::ExactCaptureRequest&) const;
    bool recordExclusionConflict() const;               // B-118 (②): kirin_hypha_record_exclusion_conflict (advisory only)
    juce::String recordErrorMessage() const;            // B-118 (③): kirin_hypha_record_error_message (io fail status / G-115-29)
    juce::String drainPairActionNotice();               // one-shot user action feedback; never persistent
    juce::String pathAnomalyMessage() const;            // B-128 (G-115-371 D3): kirin_hypha_drain_path_event (restore identity anomaly surface)
    bool licenseIsOs() const;                           // shared cached/live entitlement
    void stopPair();                                    // kirin_hypha_stop
    // --- B-073: POST Δ readout (editor display branching) --------------------------------
    int  signalStateLive() const;                      // B-113: FFI kirin_hypha_get_signal_state (heartbeat-aware, no stale Active)
    bool hasLiveInput() const noexcept { return liveInputPresent.load (std::memory_order_relaxed); }
    std::uint8_t hostCycleForDisplay() const noexcept { return hostCycle.load (std::memory_order_relaxed); }
    bool pollDelta (KirinDelta& out) const;            // FFI kirin_hypha_poll_delta (mode + Δ values)
    std::uint64_t beginAnalysisUiSession() noexcept;
    std::uint64_t analysisDisplayGeneration() const;
    bool setAnalysisDemand (std::uint64_t owner, hypha::analysis::Demand demand);
    void releaseAnalysisDemand (std::uint64_t owner);
    void endAnalysisUiSession (std::uint64_t owner);
    hypha::analysis::Demand requestedAnalysisDemand() const noexcept
    { return analysisDemandOwner.requested(); }
    bool setSpectrumChannelMode (uint8_t channelMode);  // LR/MID/SIDE; SIDE is stereo-only
    bool setSpectrumDisplaySelection (uint8_t selection, bool absoluteTarget);
    hypha::display_settings::Preference displaySettings;
    void setDisplaySettingsPreference (hypha::display_settings::Values);
    hypha::spectrum_average::Preference spectrumAverage;
    void setSpectrumAveragePreference (hypha::spectrum_average::Choice);
    bool spectrumLowScope() const noexcept;
    void setSpectrumLowScope (bool low) noexcept;
    uint8_t spectrumDisplaySelection() const noexcept
    { return preferredSpectrumDisplaySelection.load (std::memory_order_acquire); }
    uint8_t spectrumSingleChannelMode() const noexcept
    { return preferredSpectrumChannelMode.load (std::memory_order_acquire); }
    bool pollSpectrum (KirinSpectrumView& out) const;   // signed POST-PRE display snapshot
    bool pollSpectrumBatch (KirinSpectrumBatch& out, uint64_t* postContinuity = nullptr, uint64_t* deltaContinuity = nullptr, uint64_t watchWindow = 0, bool canShare = false) const;
    bool pollMidSideSpectrum (KirinMidSideSpectrumView& out, uint64_t* continuity = nullptr, uint64_t watchWindow = 0) const;
    bool pollPerceptual (KirinPerceptualView& out) const;
    bool pollPerceptualBatch (KirinPerceptualBatch& out) const;
    bool pollAbsoluteBatch (KirinAbsoluteBatch& out) const;
    bool pollPsb (KirinPsbView& out) const;
    hypha::analysis_presentation::Status pollPsbTyped (KirinPsbView& out, KirinAbsoluteHandoff&) const;
    hypha::analysis_presentation::Status pollAbsoluteBatchTyped (KirinAbsoluteBatch& out, KirinAbsoluteHandoff&, uint64_t watchWindow) const;
    hypha::analysis_presentation::Status pollPerceptualBatchTyped (KirinPerceptualBatch& out) const;
    hypha::analysis_presentation::Status pollSpectrumBatchTyped (KirinSpectrumBatch& out, uint64_t& post, uint64_t& delta, uint64_t watchWindow, bool share) const;
    hypha::analysis_presentation::Status pollMidSideSpectrumTyped (KirinMidSideSpectrumView& out, uint64_t& continuity, uint64_t watchWindow) const;
    void stageWatchPsb (uint64_t window, const KirinPsbView* shown, bool busyWhileShown,
                        uint64_t authority, uint64_t format) const;
    bool pollAnalysisSlotLabel (juce::String& out) const;
    hypha::analysis_presentation::Status pollAnalysisSlotLabelTyped (juce::String& out) const;
    hypha::analysis_presentation::Source analysisPresentationSource() const noexcept;
    bool spectrumStats (KirinSpectrumStats& out) const; // read-only validation counters
    bool pollAttackBatch (KirinAttackBatch& out) const;
    bool pollAttackEvents (KirinAttackEventBatch& out) const;
    bool pollAttackWaveform (KirinAttackWaveformBatch& out) const;
    bool pollAttackDetails (KirinAttackDetailBatch& out) const;
    bool pollAttackPreWaveform (KirinAttackWaveformBatch& out) const;
    bool pollAttackPreDetails (KirinAttackDetailBatch& out) const;
    bool pollAttackPairEvents (KirinAttackPairEventBatch& out) const;
    bool attackStats (KirinAttackStats& out) const;
    bool setAttackBand (uint8_t band);                  // DRUM band, 0 = ALL; kept across engines
    bool pollAttackBand (KirinAttackBandBatch& out) const;
    bool pollAttackBandEnvelope (std::int64_t eventSample, KirinAttackBandHitEnvelope& out) const;
    bool pollAttackBandSummary (KirinAttackBandSummary& out) const;
    uint8_t spectrumSizePreference() const              // nearest preset; exact free size stored below
    { return preferredSpectrumSize.load (std::memory_order_acquire); }
    void setSpectrumSizePreference (uint8_t index)
    {
        const uint8_t bounded = index < 5u ? index : uint8_t { 0 };
        preferredSpectrumSize.store (bounded, std::memory_order_release);
    }
    hypha::analysis_navigation::Page timePagePreference() const noexcept { return preferredTimePage.load (std::memory_order_acquire); }
    void setTimePagePreference (hypha::analysis_navigation::Page page); // PluginProcessorState.cpp
    std::uint32_t legacyTimeRestoreSerial() const noexcept { return restoredTimeSerial.load (std::memory_order_acquire); }
    bool restoredMeasureModeDefaulted() const noexcept
    { return legacyMeasureDefaulted.load (std::memory_order_acquire); }
    bool restoredPairNeedsChoice() const noexcept
    { return legacyPairReplaced.load (std::memory_order_acquire); }
    bool projectStateCouldNotBeRead() const noexcept
    { return unreadableProjectState.load (std::memory_order_acquire); }
    void dismissRestoredPairChoice() noexcept
    { legacyPairReplaced.store (false, std::memory_order_release); }
    #include "ObservatoryPreferenceProcessorApi.h"
    hypha::meter_context::MeterContext meterContextPreference() const
    {
        return hypha::meter_context::contextFromState (
            preferredMeterContext.load (std::memory_order_acquire));
    }
    hypha::meter_context::ScaleMode scaleModePreference() const
    {
        return hypha::meter_context::scaleFromState (
            preferredScaleMode.load (std::memory_order_acquire));
    }
    void setMeterContextPreference (hypha::meter_context::MeterContext value, bool notifyHost = true);
    void setScaleModePreference (hypha::meter_context::ScaleMode value);
    bool hybridVuOnRecordPreference() const noexcept;
    void setHybridVuOnRecordPreference (bool enabled);
    bool manualHybridVuSelection() const noexcept;
    void setManualHybridVuSelection (bool visible) noexcept;
    juce::String hybridVuCalibrationScope() const;
    int refreshHybridVuCalibration(); // message-thread-only presentation preference
    bool setHybridVuCalibration (int value, const juce::String& expectedScope);
    hypha::ui_write::Receipt setHybridVuCalibrationDeferred (int value, const juce::String& expectedScope);
    uint8_t luChoicePreference() const noexcept { return preferredLuChoice.load (std::memory_order_acquire); }
    hypha::metric_needle::Face metricFacePreference() const noexcept;
    void setMetricFacePreference (hypha::metric_needle::Face);
    hypha::metric_needle::ReadStatus pollReferenceLiveMetrics (KirinReferenceLiveMetricFrame&, std::uint64_t&) const;
    void setReferenceMetricObservationEnabled (bool); void serviceReferenceMetrics();
    void setLuChoicePreference (uint8_t packed); // the VU's LU face and its window, saved with the project
    void setPreSharpObservationEnabled (bool); bool pollPreSharp (KirinPreSharpFrame&) const;
    void shareMetricZero (const juce::String& scope, const hypha::metric_needle::SharedReferenceZero&, bool retiring = false);
    hypha::metric_needle::SharedReferenceZero sharedMetricZero (hypha::metric_needle::Face, bool readable);
    void shareLuZero (const hypha::lu_needle::Facts&, bool retiring = false); hypha::lu_needle::Facts sharedLuZero(); // POST to its PRE; message thread
    #include "HyphaReferenceWatchMembers.inc"
    bool isPlaying() const { return lastPlaying.load (std::memory_order_acquire); } // transport (POST pair lock)
    enum class HostTransportReport : uint8_t { absent, stopped, playing };
    HostTransportReport hostTransportReport() const noexcept { return lastHostTransport.load (std::memory_order_acquire); }
    bool isHostRecording() const noexcept { return lastHostRecording.load (std::memory_order_acquire); }
    bool hasFreshHostStopForMaximumPeak() const noexcept;
    // PRE and POST are compiled with different class layouts. The matched
    // product pair must use a fixed native channel, not each other's objects.
    bool signalUserCanStart() noexcept;
    const char* signalProductTransientBlock() const noexcept;
    const char* signalProductReleaseHint() noexcept;
    hypha::signal_measure::NativeCallback::PreReadout signalPreReadout() noexcept;
    bool stopSignalFromPre (std::uint64_t generation) noexcept;
    std::uint64_t signalUserGeneration() noexcept { return signalMeasureCallback.currentUserGeneration(); }  std::uint64_t signalUserActionId() noexcept { return signalMeasureCallback.currentUserActionId(); }
    bool handleSignalUserAction (hypha::signal_measure::NativeCallback::UserAction, std::uint64_t) noexcept;
    #include "signal/ConfirmedBufferProcessorMembers.h"
    std::uint64_t hostProcessHeartbeatValue() const noexcept
    {
        return hostProcessHeartbeat.load (std::memory_order_acquire);
    }
    juce::String preName() const   { return persistName; }       // PRE self name (= identity.name)
    juce::String hostTrackName() const { return hostTrackDisplayName; }
    void setWatchWindow (std::uint64_t&, bool, hypha::watch::ViewCodes, hypha::watch::Cause, bool);
    void touchWatchWindow (std::uint64_t id); // message thread only
    juce::String instanceId() const { return persistInstanceId; } // for the empty-name 8-char fallback
    void setPreName (const juce::String& name);                   // persist + kirin_hypha_set_pre_name (live, sanitized in FFI)
    #include "WatchRequestProcessorApi.h"
    bool measureAlive() const;      // FFI kirin_hypha_measure_alive (LED Error state)
    bool heartbeatLive() const;     // B-115: FFI kirin_hypha_heartbeat_live (processBlock liveness / POST pair lock)
    // UI/analysis demand only. Transport may remain true while the host bypasses
    // this insert. Loss of callbacks is not proof that the transport stopped.
    bool activelyProcessingPlayback() const { return isPlaying() && hostTransportReport() == HostTransportReport::playing && heartbeatLive() && ! isNonRealtime() && signalStateLive() != KIRIN_SIGNAL_STATE_BYPASSED; }
    bool recordAcknowledged() const;// FFI kirin_hypha_record_acknowledged (PRE Record banner / RecordActive LED)
    bool presetAvailable() const;   // FFI kirin_hypha_preset_available (PresetAvailable LED)
    bool addMark (const juce::String& tag); // FFI kirin_hypha_add_mark (POST Mark → Good/Fix/Hold)
    bool addNote (const juce::String& memo); // sample-exact POST NOTE during Record
    #include "PluginProcessorPairApiMembers.h"
    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    #include "OptionalAnalysisProcessorApi.h"
    hypha::update::ServiceOwner updateServiceOwner;
    friend class hypha::snapshots::Source;
    friend class LiveTimingFixtureAccess; // no runtime method or product policy override
    hypha::HostProcessClock readHostProcessClock (int frames = 0) const; mutable hypha::HostAuxiliaryClock stoppedVst3Mirror; mutable hypha::HostClockContinuity hostClockContinuity; // audio thread, once per block
    static bool bufferIsSilent (const juce::AudioBuffer<float>& buffer); // B-107: peak < -140 dBFS (parity)
    std::atomic<bool> liveInputPresent { false }; mutable std::atomic<std::uint8_t> hostCycle { 0 }; // Display only: Watch rests; cycle 0 unknown, 1 on, 2 off

    // B-070/B-126: message-thread one-shot after restore or its grace deadline, even without
    // processBlock. Identity and existing Watch IO are bound together while stopped too.
    void requestServiceTimer();
    void handleAsyncUpdate() override;
    void timerCallback() override;        // B-126: one-shot non-RT enable barrier
    KirinPairCandidateResult applyPairCandidate (const juce::String&, const juce::String&, bool automatic);
    void serviceReferencePendingAudition();
    bool referencePendingAuditionNeedsService() const;
    void serviceReferenceTracking();            // B・V の追従（1 秒ごと）
    bool referenceTrackingNeedsService() const;
    double referenceTrackingNextAtMs = 0.0;     // message thread only
    mutable hypha::reference_audition::WindowLoudnessCache referenceWindowCache; // message thread only
    hypha::reference_audition::LiveALevel referenceCurrentALevel() const;
    hypha::reference_audition::LiveALevel referenceLiveALevel (bool windowOnly = false, int windowBlocks = 100, int minimumBlocks = 0) const;
    bool requestReferenceAudition (int slot);
    void applyHeldFormatIfRecordReleased(); // B-961: re-prepare held during Record, applied after
    void enableWritesNow();               // B-070 set_identity -> enable_*_writes -> readback
    void publishWatchTrackUnderHandleLock(); void publishWatchWindowUnderHandleLock();
    void restorePersistedPairUnderHandleLock();
    bool serviceRequestedAnalysisUnderHandleLock();
    void normalizeSpectrumSelectionForInputChannels (int channels) noexcept;
    static hypha::local_blind::CaptureSide localBlindCaptureSide (Role) noexcept;
    static hypha::local_blind::CaptureServiceHooks localBlindCaptureHooks (KirinHyphaProcessorBase&);
    bool acceptLocalBlindProductPair (const hypha::local_blind::ExactCaptureRequest&,
                                      const hypha::local_blind::ExactRangeCapture& post,
                                      const hypha::local_blind::ExactRangeCapture& pre);
    bool releaseLocalBlindProductScope (std::uint64_t scopeEpoch);
    void serviceLocalBlindProductSession();
    bool stopLocalBlindCaptureForFormatChange (double sampleRate,
                                               const std::vector<uint8_t>& channelRoles);
    void startLocalBlindCaptureForPreparedFormat();
    void startPreparedFormatServices();
    void prepareLiveCompareForPreparedFormat();
    void stopLiveCompareForFormatChange (bool waitForReaders = true);
    void processLiveCompare (juce::AudioBuffer<float>&, const hypha::HostProcessClock&,
                             bool bypassed, bool nonRealtimeMode, bool outputTaken,
                             bool* ordinaryPostUnchanged = nullptr) noexcept;
    void processComparisonPaths (juce::AudioBuffer<float>&, const hypha::HostProcessClock&,
                                 bool timelineActive, bool bypassed, bool nonRealtimeMode,
                                 bool parameterFlush = false);
    hypha::output_owner::States outputStatesRealtime (bool appCallback) noexcept;
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL)
    hypha::output_owner::States appOutputStatesRealtime() noexcept { return outputStatesRealtime (true); }
   #endif
    #include "SignalProcessorMembers.h"
    #include "ProcessorBlindLiveMembers.h"

    #include "MeasureProcessorMembers.h"
    juce::CriticalSection handleLock;                  // guards hyphaHandle vs editor poll / create / destroy
    // The last lock of all: the pointer alone. Whoever replaces the engine holds handleLock and, for the swap, this.
    // The Reference asks for its gate and for Record while it holds its own locks, and handleLock's owner enters the
    // Reference: so those answers take only this one, and hold it for one engine call that never comes back here.
    juce::CriticalSection engineSwapLock;
    KirinHypha* hyphaHandle = nullptr;                 // owned; reused across same-format prepareToPlay; destroyed on incompatible reprepare/dtor
    hypha::signal_state_contract::HostComponentActivation hostComponentActivation; // guarded by handleLock; spans prepares
    kirin::PreparedFormat preparedFormat;              // rate + channel roles bound to hyphaHandle
    std::atomic<uint8_t> preparedProductMode {
        static_cast<uint8_t> (kirin::PreparedProductMode::none) };
    kirin::HeldFormat heldFormat;                      // reprepare refused during Record, not forgotten
    std::atomic<bool> formatChangeHeld { false };      // audio thread: stop feeding the stale engine
    bool lastProcessPositionValid = false;             // audio-thread local transport position cache
    bool lastProcessHadPosition = false;               // previous callback had an adjacent sample range
    int64_t lastProcessPositionSamples = 0;            // audio-thread local transport position cache
    uint64_t lastProcessNumFrames = 0;                 // previous host range length for continuity
    bool recordStartWindowLatched = false;             // audio-thread Record start gate; reset outside Record
    bool recordNativeRangeLatched = false;              // first host native-range callback per Record
    hypha::signal_state_contract::WatchSilenceGate watchSilenceGate; // Watch-only; sample-counted, RT-safe
#include "PluginProcessorPersistedHostMembers.h"
    std::atomic<bool> writesEnabled { false };         // plugin_data writes enabled (idempotent guard)
    std::atomic<bool> enablePending { false };         // B-126: set by prepare/processBlock, observed by the Timer
    std::atomic<int>  enableDelayTicks { 0 };          // prepare fallback restore grace; setState clears it
    hypha::automatic_pair::State automaticPair;
    std::atomic<bool> stateInformationSeen { false };  // setStateInformation reached this instance at least once
    hypha::analysis::OwnerState analysisDemandOwner;
    hypha::analysis::ApplicationState analysisApplication; // guarded by handleLock
    std::atomic<std::uint64_t> analysisPresentationReset { 0 }; // display-only reset invalidation (all editors)
    std::atomic<uint8_t> preferredSpectrumSize { 3 };      // new/no-size state opens at 200%
    // Packed into one atomic so a concurrent host state read can never persist mismatched axes.
    std::atomic<uint32_t> preferredEditorSize { (600u << 16u) | 400u }; // DisplayState v3
    std::atomic<bool> legacyMeasureDefaulted { false }, legacyPairReplaced { false }; // display only; never saved
    std::atomic<bool> unreadableProjectState { false }; // non-empty state failed both supported decoders
    std::atomic<uint8_t> preferredMeasureMode { 0 }, preferredAutoPlan { 0 }; // AUTO page, list (0 quick, 1 full); never a run
    std::atomic<uint8_t> preferredObservatoryDomain { 0 }; // DisplayState v2; LEVEL
    std::atomic<hypha::analysis_navigation::Page> preferredTimePage { hypha::analysis_navigation::Page::meters };
    std::atomic<std::uint32_t> restoredTimeSerial { 0 }; // includes same-domain TIME restores
    std::atomic<uint8_t> preferredObservatoryTarget { 0 }; // DisplayState v2; absolute
    std::atomic<uint8_t> preferredObservatoryTimeRange { 0 }; std::atomic<int> preferredLevelSplit { -1 }; std::atomic<uint32_t> levelSplitRestores { 0 }; // DisplayState v2; 30 s / level_graph_share
    std::atomic<uint8_t> preferredMeterContext {
        hypha::meter_context::stateValue (hypha::meter_context::defaultContext) };
    std::atomic<uint8_t> preferredScaleMode {
        hypha::meter_context::stateValue (hypha::meter_context::defaultScale) };
    std::atomic<bool> preferredHybridVuOnRecord { true }; // DisplayState v5; legacy default ON
    // Retained across editor close/reopen for this loaded instance; not a DAW-saved preference.
    std::atomic<bool> manualHybridVuSelected { false };
    hypha::vu_calibration::Preference hybridVuCalibration;
    std::atomic<uint8_t> preferredMetricFace { 255 }; // absent new state follows the legacy VU/LU selection
    std::atomic<uint8_t> preferredLuChoice { 0 }; hypha::lu_needle::SharedZero luSharedZero;
    hypha::metric_needle::SharedMetricZero metricSharedZero; hypha::shared_zero::Reader sharedZeroReader;
    hypha::metric_needle::ChainDemand metricChainDemand;
    std::uint64_t sharedMetricRevision = 0; // Message-thread publication sequence across B/C roles.
    std::atomic<uint8_t> preferredSpectrumChannelMode { KIRIN_SPECTRUM_CHANNEL_LR };
    std::atomic<uint8_t> preferredSpectrumDisplaySelection { KIRIN_SPECTRUM_CHANNEL_LR };
    std::atomic<bool> preferredSpectrumLowScope { false }; // like M/S: this instance only
    std::atomic<uint8_t> preferredAttackBand { 0 };        // editor-lifetime; not persisted
    #include "ProcessorReferenceTransportMembers.h"
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KirinHyphaProcessorBase)
};
