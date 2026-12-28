#pragma once
#include "ReferenceBlockLimit.h"
#include "ReferenceBoardRenderProof.h"
#include "ReferenceMetricLeaseEpoch.h"

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <future>
#include <limits>
#include <map>
#include <memory>

#include "ReferenceAuditionController.h"
#include "ReferenceAudioPages.h"
#include "ReferenceCandidatePreparationTransport.h"
#include "ReferenceLibraryReceived.h"
#include "ReferencePresetAdoptionTransport.h"
#include "ReferencePresetSelectionTransport.h"
#include "ReferenceRecoveryTransport.h"
#include "ReferenceRuntimeV2Alignment.h"
#include "ReferenceRuntimeV2Blind.h"
#include "ReferenceRuntimeV2Presentation.h"
#include "ReferenceComparisonSettings.h"
#include "ReferenceRuntimeV2Repository.h"
#include "ReferenceVersionReattachIntent.h"
#include "ReferenceRuntimeEventTransport.h"
#include "ReferenceRuntimeABinding.h"
#include "ReferenceRuntimeACapture.h"
#include "ReferenceRuntimeV2Source.h"
#include "ReferenceTrackingGain.h"
#include "ReferenceVersionIdentify.h"
#include "ReferenceRuntimeV2SourceCache.h"
#include "ReferenceCalibrationObservation.h"
#include "ReferenceContentAlignment.h"
#include "ReferenceDeferredControl.h"
#include "ReferenceNormalPath.h"
#include "ReferencePageRetirementObservation.h"
#include "ReferenceDevicePagePreparation.h"
#include "ReferenceVisualTimeline.h"

namespace hypha::reference_audition
{
    namespace metrics { class Runtime; class SetRuntime; class SeriesCache; }
    struct RuntimeDevicePageProbe;
    class RuntimeV2Controller final : private juce::Thread
    {
    public:
        using SelectionGate = std::function<bool(bool)>;

        explicit RuntimeV2Controller (juce::File transportRootIn = RuntimeV2Repository::transportRoot(),
                                      SelectionGate = {}, bool wholeVersionComparison = false,
                                      LibraryReceivedWriter::Store = {}, std::function<void()> selectionReady = {},
                                      bool deferInitialMedia = false);
        ~RuntimeV2Controller() override;

        void configure (RuntimeIdentity, double hostSampleRate, int hostChannels);
        void disconnect();
        // First actual Reference view opens media for this instance, not merely a restored choice.
        // Closing the view does not interrupt an already authorized comparison.
        void permitInitialMedia() noexcept
        { if (! initialMediaAllowed.exchange (true, std::memory_order_acq_rel)) notify(); }
        // Control demand only; audio processing never reads this publication or starts work.
        void setMetricObservationEnabled (bool enabled) noexcept
        { if (metricObservationEnabled.exchange (enabled, std::memory_order_acq_rel) != enabled) notify(); }  // 本体が定期に同じ値を置くので、替わった時だけ起こす
        void setMetricOwnershipLease (std::shared_ptr<void> lease);
        void setMetricSeriesCache (std::shared_ptr<metrics::SeriesCache> cache);
        void setMetricContext (bool enabled, const juce::String& setId, std::uint64_t generation);
        ReferenceChoice savedChoice() const;
        void restoreChoice (const ReferenceChoice&);
        Snapshot snapshot() const;
        VisualBinding visualBinding() const;
        bool selectPreset (const juce::String&);
        bool selectCheck (const juce::String&);
        bool selectCandidate (const juce::String&, const juce::String& expectedRevision = {});
        bool selectCue (const juce::String&);
        bool selectLibraryVersion (const juce::String&, bool automatic = false);
        bool selectLibrarySong (const juce::String&);
        bool selectLibraryCheck (const juce::String&);
        bool retryPresetSelection();
        bool retryCandidatePreparation();
        bool requestRecovery();

        void observeTransport (std::int64_t hostPosition, bool positionValid,
                               bool playing) noexcept;
        void setContentObservationEnabled (bool enabled) noexcept;
        void setQueuedContentObservationEnabled (bool enabled) noexcept;
        void observeAInput (const juce::AudioBuffer<float>&,
                            std::int64_t hostPosition,
                            bool positionValid,
                            bool playing,
                            bool auditionAllowed, bool confirmAudible = true) noexcept;
        void enableCaptureTrace() noexcept { captureTrace.enabled.store (true, std::memory_order_release); }
        chain_trace::VersionTraceRow captureTraceRow (bool chosen) const noexcept
        {
            return { true, chosen, contentObservationDemands.load (std::memory_order_relaxed),
                captureTrace.captureStatus, appliedSelectionGeneration.load (std::memory_order_acquire),
                aCapture.continuity(), captureTrace.accepted, captureTrace.dropped,
                captureTrace.capture.load (std::memory_order_relaxed), captureTrace.search.load (std::memory_order_relaxed) };
        }
        void confirmAOutput() noexcept { aAudibleConfirmations.fetch_add (1, std::memory_order_release); }
        enum class StartResult { started, preparing, stale, refused };
        StartResult startB (double aIntegratedLoudness, double aMaximumTruePeakDbtp,
                           std::uint64_t queuedGeneration = 0, const juce::String& expectedPlaybackIdentity = {}, const std::function<void()>& takeOver = {}) noexcept;
        StartResult resumeHeldResult (std::uint64_t, const juce::String&) noexcept;
        bool selectB (double aIntegratedLoudness, double aMaximumTruePeakDbtp,
                      std::uint64_t queuedGeneration = 0, const juce::String& expectedPlaybackIdentity = {}) noexcept;
        std::uint64_t normalSelectionTicket() const noexcept { return normalSelectionGeneration.load (std::memory_order_acquire); }
        void selectA (bool allowFade = true, bool explicitPress = false) noexcept;
        bool explicitAReturnPending() const noexcept
        {
            const auto token = explicitAReturnToken.load (std::memory_order_acquire);
            return token != 0 && token == normalReturnToken.load (std::memory_order_acquire);
        }
        void retireExplicitAReturn() noexcept;
        void invalidateMatchOffer();
        void setDataOnlySelection (bool selected) noexcept { dataOnlySelection.store (selected, std::memory_order_release); }
        // 押す前に確かめておく B の曲（可能性の高い順）。空なら今ある先読みを保つ（件数と容量の上限は作業スレッド）。
        void preloadSongs (std::vector<juce::String>);
        // Non-RT ownership decisions must not treat the last rendered block as a current claim.
        bool hasCurrentOutputClaim() const noexcept { return outputSelected() || returningToA() || blind.ongoing(); }
        bool hasOutputPath() const noexcept { return bSelected.load (std::memory_order_acquire) || returningToA() || normalAudible.load (std::memory_order_acquire) || blind.ongoing(); }
        bool canTransferOutputGate() const noexcept { return !bSelected.load (std::memory_order_acquire) && !blind.ongoing(); }
        bool returningToA() const noexcept { return normalReturnToken.load (std::memory_order_acquire); }
        bool outputSelected() const noexcept { return bSelected.load (std::memory_order_acquire); }
        enum class BlindRejectStage { none, ready, revoked, proof, sourceRead, transport, position, outside, occupied,
                                      outputGate, startSession, postStartValidation, publication };
        bool startBlind (double, double, BlindRejectStage* = nullptr) noexcept;
        bool approveBlindLowerAAndStart (double, double) noexcept;
        bool selectBlindStimulus (int) noexcept;
        bool answerBlind (int) noexcept;
        bool revealBlind() noexcept;
        void endBlind() noexcept;
        void suspendAudition() noexcept;
        bool renderSelectedB (juce::AudioBuffer<float>&, std::int64_t hostPosition,
                              bool positionValid, bool auditionAllowed = true) noexcept;
        bool renderSelectedB (juce::AudioBuffer<float>&, std::int64_t hostPosition,
                              bool positionValid, bool auditionAllowed,
                              bool normalReturnAllowed, bool normalTarget = true, std::uint64_t currentBlindSafety = 0,
                              float* normalBlend = nullptr, bool* loweredBlind = nullptr, BoardRenderedGain* = nullptr) noexcept;
        void loseAudibleConfirmation() noexcept;
        // 選んでいるあいだの追従（メッセージスレッドから 1 秒ごと）。history は 10 Hz のメーター履歴、
        // aSessionPeakDbtp は A のセッションの max TP。V と、追従にした役（B）だけが動き、C は固定。
        RematchResult rematch (double aLoudness, double aSessionPeakDbtp) noexcept; // C の MATCH をもう一度
        VersionIdentity identifyVersions (const KirinFingerprint&, std::int64_t endTick); // （メッセージスレッド）
        TrackingAction followSelection (const std::vector<KirinMeterHistoryEntry>& history,
                                        double aSessionPeakDbtp) noexcept;
        void setTrackingEnabled (bool enabled) noexcept { trackingEnabled.store (enabled, std::memory_order_release); }
        // 承認して A を下げている量（0 以下）。MATCH・追従・やり直しの上限はこの量を足した後の音で見る。
        void setHeldAttenuation (double db) noexcept { heldAttenuationDb.store (std::min (0.0, db), std::memory_order_release); }
        // B（REF）の役は B セットの曲だけを鳴らす。曲を選ぶまでは何も準備しない（C の Preset に落ちない）。
        // REFERENCE の面が出ている間は、見回りを静かにしない。
        void setPresentedDemand (bool presented) noexcept;
        void setSongsOnly (bool enabled) noexcept { songsOnly.store (enabled, std::memory_order_release); notify(); }
        void prepareSelectionsBeforeReturn() noexcept { prepareBeforeReturn.store (true, std::memory_order_release); }
        // library を読み終えたことを Kirin OS へ返す役にする。3 つの役は同じ library を読むので、1 つの役だけが返す。
        void reportLibraryReceived() noexcept { reportsLibraryReceived.store (true, std::memory_order_release); }
        bool awaitingPreparedLevel() const;
        int preparedMatchWindowBlocks() const;
        void supplyPreparedLevel (double loudness, double peak);
        bool trackingAudible() const noexcept  // FOLLOW A の B・C は押した時の MATCH で固定（追従しない）
        { return trackingEnabled.load (std::memory_order_acquire) && ! followA.load (std::memory_order_acquire)
              && bSelected.load (std::memory_order_acquire) && ! blind.ongoing(); }
        // MATCH の A 側の窓の長さ（10 Hz のブロック数）。追従する役は 10 秒、固定する役（C）は Cue と同じ長さ。
        int matchWindowBlocks() const;
        int matchWindowBlocksFor (bool follow) const;  // その流し方での A の窓（FOLLOW A は ALL）
        // 停止・シークで A に戻った選択を、同じ音（playback identity）・同じ gain のまま戻す。
        // 利用者が A を押す・別の音にする・試聴を止められたときは忘れる（forgetHeldSelection）。
        bool resumeHeld (std::uint64_t selectionGeneration, const juce::String& playbackIdentity) noexcept;
        bool hasHeldSelection() const;
        std::optional<std::uint64_t> takeRefusal(); bool sourceRefused() const; bool readRefused() const; bool startMetRefusal() const noexcept { return startRefused.load (std::memory_order_acquire); } RefusalMark refusalMark() const; std::uint64_t requestedGeneration() const; // 今の選択の世代（状態の selectionGeneration と比べる）
        juce::String heldPlaybackIdentity() const;
        void forgetHeldSelection();
        bool versionReattachWaiting() const;
        bool cancelVersionReattach() noexcept;
        // A へ切る道（ライブラリが公開を引っ込めた・音源が確かめられない）で戻す控えを消した。比べる制御が一度だけ読み、
        // 鳴っていた役を「音源が変わった」で止める（同じ音が戻っても勝手に鳴り直さない）。
        bool takeHeldWithdrawn() noexcept { return heldWithdrawn.exchange (false, std::memory_order_acq_rel); }
        // B・C の流し方：false＝LOOP（Kirin OS の決めた区間を繰り返す、既定）、true＝FOLLOW A（A の DAW の位置から曲全体）。
        // 切り替えだけでは鳴らし始めない。V では何もしない。手のずらしは秒（正で参照曲が先へ進む）。鳴っている役は、新しい
        // 写像と新しい流し方の決まりで決めた gain を一組で渡す（A の値はその流し方の窓で）。決められなければ新しい写像を
        // 無音で渡して A へ戻し false。前の流し方で決めた戻しの gain は捨てる（止めている間に替えた時も）。
        bool setFollowA (bool, double aLoudness = std::numeric_limits<double>::quiet_NaN(),
                         double aSessionPeakDbtp = std::numeric_limits<double>::quiet_NaN()) noexcept;
        void setFollowOffsetSeconds (double) noexcept;
        double followOffsetSeconds() const noexcept;

    private:
        #include "ReferenceRuntimePreparationMembers.h"

        #include "ReferenceRuntimeEventSessionMembers.h"

        AudioPages& currentPages() const noexcept { return *activePages.load (std::memory_order_acquire); }
        AudioPages& nextPages() noexcept { return &currentPages() == &pages ? preparedPages : pages; }
        void activatePageBank (AudioPages&) noexcept; // Working thread, existing publication only.
        PageRetirementObservation::Ticket requestBankRetirementObservation (const AudioPages&) noexcept;
        bool sawBankRetirementObservation (const PageRetirementObservation::Ticket&) const noexcept;
        friend class ReferenceComparisonController;
        void observeBankRetirementAtComparisonExit() noexcept;
        struct VersionBankBinding
        {
            AudioPages* bank = nullptr;
            std::uint64_t open = 0, activation = 0, mapping = 0;
        };
        VersionBankBinding readVersionBankBinding() const noexcept;
        bool versionBankStillCurrent (const VersionBankBinding&) const noexcept;

        void run() override;
        bool catalogNeedsSongFileFacts (bool mediaAllowed) const noexcept;
        bool holdVersionBlindDuringCallbackGap (std::uint64_t heartbeat) const;
        struct DeviceStandbyStage
        {
            std::uint64_t slot, open, activation;
            std::uint64_t configuration, selection, audition, normalSelection, mapping, outputGate, previousOpen;
            juce::String playback;
            std::chrono::steady_clock::time_point deadline;
        };
        #include "ReferenceVReaderSwapMembers.h"
        struct DeviceControlObservation
        {
            VersionBankBinding current;
            NormalPath path;
            std::uint64_t input;
            std::int64_t sourcePosition;
        };
        bool deviceControlStillCurrent (const RuntimeDevicePageProbe&, const DeviceControlObservation&) const noexcept;
        std::optional<DeviceControlObservation> readDeviceControlLocked (const RuntimeDevicePageProbe&) const;
        // Working-thread preparation/readback only. Neither operation changes the active bank.
        std::optional<DeviceStandbyStage> stageDevicePagePreparation (
            const RuntimeDevicePageProbe&, const PageRetirementObservation::Ticket&);
        bool probeStagedDevicePagePreparation (const RuntimeDevicePageProbe&, const DeviceStandbyStage&) const;
        void serviceACapture (const Configuration&);
        void applyConfiguration (const Configuration&);
        void refreshWorkspace (const Configuration&, std::int64_t nowMs);
        void serviceBlindPreparation (const Configuration&, const RuntimeCandidate&, const RuntimeCue&,
                                      const std::shared_ptr<const RuntimeSource>&, Snapshot&,
                                      const StagedVersionPosition* = nullptr);
        void publish (Snapshot);
        void publishReady (Snapshot, std::shared_ptr<const RuntimeSource>, const RuntimeCue&);
        void publishLocked (Snapshot);
        bool requestSelection (const juce::String& kind, const juce::String& id,
                               const juce::String& expectedRevision = {}, std::int64_t expectedManifest = -1);
        std::int64_t mappedSourcePosition (std::int64_t hostPosition) const noexcept;
        // DAW の位置に合わせない曲（別の曲の B・C）は、選んだときの DAW の位置を起点に Cue の頭から進む。押したとき・
        // 自動で戻すときに今の位置がその Cue の外（選んだ後に頭へ戻した・Cue を過ぎた）なら、今の位置を起点に Cue の
        // 頭から鳴らし直す。DAW の位置に合わせる曲（同じ Work・V）は置き直さない（位置を動かすのは利用者）。
        bool restartsAtCueStart() const noexcept;
        bool restartCueAtPlayhead (std::int64_t hostPosition) noexcept;
        bool prepareReferenceGain (double aIntegratedLoudness,
                                   double aMaximumTruePeakDbtp,
                                   std::uint64_t selectionGeneration, const juce::String& expectedPlaybackIdentity) noexcept;
        StartResult activatePreparedB (std::uint64_t selectionGeneration, const std::function<void()>& takeOver = {}) noexcept;
        bool startBlindWithApproval (double aIntegratedLoudness,
                                     bool approveLowerA, BlindRejectStage* = nullptr, ReferenceBlindApproval = {},
                                     bool inheritNormalGate = false) noexcept;
        std::uint64_t acquireOutputGate() noexcept;
        void releaseOutputGate (std::uint64_t token) noexcept;
        void releaseActiveOutputGate() noexcept;
        void beginAuditionEventSession (std::uint64_t bBaseline) noexcept;
        void requestAuditionReturnEvent (std::uint64_t aBaseline) noexcept;
        void beginBlindEventSession (const RuntimeV2BlindSnapshot&) noexcept;
        void completeBlindEventSession (const RuntimeV2BlindSnapshot&) noexcept;
        void serviceRuntimeEvents();
        bool requestLibraryRecovery();
        void serviceLibraryRecovery();
        void serviceRecoveryAcknowledgement();
        void servicePresetSelectionAcknowledgement();
        void serviceCandidatePreparationAcknowledgement();
        void serviceDeferredAudioThreadActions();
        void serviceOutputRetirement();
        bool readNormalPath (NormalPath&) const noexcept;
        void beginSwitchBlend (const NormalPath&) noexcept;
        void finishSwitchBlend() noexcept;
        bool renderOutgoingSong (std::int64_t hostPosition, int channels, int frames) noexcept;
        void revokeAuditionPublication() noexcept;
        // 鳴っている（A へ戻るフェード中を含む）役の選択を替える。先に公開を取り消すと Audio Thread が
        // フェードを掛けずに A を返す（ぷつっと切れる）ので、フェードが終わってから作業スレッドが取り消す。
        // stateLock を持って呼ぶ。待つのは最長 revokeFadeLimitMs。
        void revokeAfterFadeLocked() noexcept;
        bool deferredRevokeWaiting() noexcept; // 作業スレッド：フェードの終わりを待っているあいだ true
        void failClosedToA (bool libraryVersionOmitted = false) noexcept;
        void invalidateBlind() noexcept;
        void failClosedToAFromAudioThread() noexcept;
        void invalidateBlindFromAudioThread() noexcept;
        bool invalidateOwnerBlind() noexcept;

        const juce::File root;
        const bool versionComparison;
        const bool deferredReferenceMedia;
        std::atomic<bool> initialMediaAllowed;
        const SelectionGate selectionGate;
        std::atomic<bool> dataOnlySelection { false }; // Non-RT starts also check this when an output gate is retained for a fade.
        const std::function<void()> selectionReady;  // 新しい選択を公開した（待っている役を次の周期まで待たせない）
        RuntimeV2Repository repository;
        RuntimeABindingRepository aBindingRepository;
        RuntimeACapture aCapture;
        RuntimeV2SourceRepository sourceRepository;
        RuntimeV2SourceCache sourceCache;
        RuntimeV2MeasurementRepository measurementRepository;
        RuntimeV2AlignmentRepository alignmentRepository;
        RuntimeV2ProfileRepository profileRepository;
        RuntimeV2PresentationRepository presentationRepository;
        RecoveryTransport recoveryTransport;
        PresetSelectionTransport presetSelectionTransport;
        CandidatePreparationTransport candidatePreparationTransport;
        PresetAdoptionTransport presetAdoptionTransport;
        RuntimeEventTransport eventTransport;
        LibraryReceivedWriter libraryReceivedWriter; // 作業スレッドだけが触る
        juce::String sourceRetryKey, sourceRetryFailure, sourceVerifiedSelectionKey;
        std::int64_t sourceRetryAtMs = 0;
        std::int64_t pendingSourceFailureSinceMs = 0; // stateLock; no saved or RT state.
        juce::String pendingSourceFailureReason;
        int sourceRetryCount = 0; bool retryingBlockedRead = false;
        AudioPages pages;
        AudioPages preparedPages;
        std::atomic<AudioPages*> activePages { &pages };
        PageRetirementObservation bankRetirement;
        std::atomic<bool> prepareBeforeReturn { false }, reportsLibraryReceived { false };
        std::optional<WorkspaceSelection> preparedWorkspace; // Worker-owned; never read by the callback.
        std::launch stagedSearchLaunch = std::launch::async;
        PositionSearch positionSearch;  // Worker-owned.
        SourceVerification sourceVerification;  // Worker-owned.
        SongPreload songPreload;  // Worker-owned.
        std::vector<juce::String> songPreloadWanted, songPreloadReady;  // stateLock
        LiveLevelReading latestLiveLevel;  // stateLock：押したときと定期の A の値
        std::int64_t songBankRetiringSinceMs = 0;  // Worker-owned：切替で前の曲の面を閉じるのを待っている
        std::uint64_t announcedSelectionGeneration = 0;  // Worker-owned：selectionReady で知らせた世代
        bool sourceCheckBlocked = false;  // Worker-owned：走っている確かめの空きを待っている押下がある
        bool sourceRecheckSoon = false;  // Worker-owned：確かめが見張りと重なった。次の周期を待たず見直す
        int sourceRecheckPolls = 1;  // Worker-owned
        std::atomic<bool> pairedSongSwitch { true };
        std::vector<std::future<juce::String>> retiredSourceVerifications;  // Worker-owned.
        std::vector<std::future<RuntimeContentAlignment>> retiredVersionSearches;  // Worker-owned.
        PreparedReturn preparedReturn; // stateLock; level readiness is not permission to play the new PCM.
        RuntimeV2Blind blind;
        mutable juce::CriticalSection stateLock;
        juce::CriticalSection outputGateLock;
        Configuration requestedConfiguration;
        RequestedSelection requestedSelection;
        juce::String changeNotesCacheKey; // Worker-owned: only the selected Version, never all library bodies.
        ChangeNotesReadResult changeNotesCache;
        std::uint64_t appliedConfigurationGeneration = 0;
        std::atomic<std::uint64_t> appliedSelectionGeneration { 0 }; // 作業スレッドが書き、公開の状態に写す
        std::shared_ptr<const RuntimeWorkspace> workspace;
        std::shared_ptr<const RuntimeAdoptedVersions> adoptedVersions; // stateLock
        std::shared_ptr<const RuntimeLibraryPreparation> libraryPreparation; // stateLock：Kirin OS の準備の状態
        VersionIdentifier versionIdentifier; // Version の指紋（作業スレッドが読み、メッセージスレッドが照合する）
        std::optional<RuntimeABinding> activeABinding;
        RuntimeFiles activeRuntimeFiles;
        std::unique_ptr<metrics::Runtime> metricRuntime;
        std::unique_ptr<metrics::SetRuntime> metricSetRuntime;
        juce::String metricSetId; // stateLock; the upper controller chooses the set and priority role.
        std::uint64_t metricContextGeneration = 0; // stateLock
        std::shared_ptr<metrics::SeriesCache> metricSeriesCache; // stateLock mailbox; shared B/C LRU
        std::shared_ptr<void> metricOwnershipLease; // stateLock mailbox; applied only by worker
        metrics::LeaseEpoch metricOwnershipEpoch; // stateLock; rejects old publication before worker applies lease
        bool metricOwnershipManaged = false; // stateLock; legacy isolated tests may omit leases
        std::atomic<bool> metricObservationEnabled {false};
        // 静かな見回り（ReferenceRuntimeV2Quiet.cpp）。presentedDemand のほかは作業スレッドだけが触る。
        bool nothingNeedsService (const Configuration&) const;
        bool checkingBehind() const;
        int quietTick (const Configuration&, int& untilPoll); int quietWaitNow (int planned, int busyWaitMs) const;
        std::atomic<bool> presentedDemand { false };
        bool quietNow = false;
        double lastNeededMs = 0.0, quietRefreshedMs = 0.0, recheckAtMs = 0.0;  // recheckAtMs: 次の確かめ直し
        std::uint64_t quietStamp = 0;
        std::shared_ptr<const RuntimeSource> workerSource;
        std::uint64_t workerSourceGeneration = 0;
        std::shared_ptr<const RuntimeSource> publishedSource;
        std::int64_t visualSourceCueStart = 0, visualSourceCueEnd = 0;
        juce::String activeSourceKey;
        juce::String activeMappingKey;
        juce::String activeContentMappingKey;
        std::atomic<std::uint64_t> contentMappingContinuity { 0 };
        std::atomic<bool> copyCorrespondence { false };
        juce::String activePublishedSelectionKey;
        juce::String blindContextKey;
        juce::String blindPreparationKey;
        juce::String legacyVersionLookupKey, legacyVersionChoice;
        CalibrationObservation calibrationObservation;
        juce::String activePresetAdoptionKey;
        Snapshot currentSnapshot;
        juce::String retainedPublicationIssue;  // stateLock：前の公開のまま使っている理由のコード（Snapshot::publicationIssue）
        PreparedNormalSelection preparedNormalSelection;
        struct HeldSelection
        {
            juce::String playbackIdentity;
            PreparedNormalSelection facts;  // 最後に掛けていた gain と、その時の値（追従で動いた後の値）
            bool valid = false;
        } heldSelection; // stateLock
        double trackingAnchorDb = 0.0; // stateLock：鳴っている選択の MATCH の gain（追従の幅の中心）
        std::atomic<bool> heldWithdrawn { false };
        void holdCurrentGainLocked() noexcept;
        // MATCH の結果（失敗・承認の下げ幅）を書くのはこの 2 つだけ。試みの始めに前の失敗を必ず消す（成功しても前の
        // 失敗が残ると、古い量の承認が出る）。stateLock を持って呼ぶ。
        void beginMatchLocked() noexcept;
        void failMatchLocked (MatchFailure, double neededAttenuationDb) noexcept;
        void noteShortfallLocked (double shortfallDb, double requiredGainDb) noexcept;
        // 決めた gain を掛け、状態の値（A・調整後・差）を合わせる。stateLock を持って呼ぶ。
        void applyMatchedGainLocked (double gainDb, double aLoudness, double aPeakDbtp,
                                     double sourceLoudness, double sourcePeakDbtp) noexcept;
        RuntimeEventContext activeEventContext;
        RuntimeCandidate activeEventCandidate;
        RuntimeCue activeEventCue;
        std::shared_ptr<const RuntimeSource> activeEventSource;
        std::deque<AuditionEventSession> auditionEventSessions;
        std::optional<BlindEventSession> blindEventSession;
        std::optional<RecoveryRequest> pendingRecoveryRequest;
        std::optional<PresetSelectionRequest> pendingPresetSelectionRequest;
        std::optional<RuntimeGlobalPresetCatalogEntry> pendingPresetSelectionTarget;
        std::optional<RuntimeGlobalPresetCatalogEntry> failedPresetSelectionTarget;
        std::optional<CandidatePreparationRequest> pendingCandidatePreparationRequest;
        std::optional<CandidatePreparationTarget> failedCandidatePreparationTarget;
        std::int64_t recoveryStatusExpiresAtMs = 0;
        std::int64_t presetSelectionWaitingSinceMs = 0;
        std::int64_t presetSelectionStatusExpiresAtMs = 0;
        std::int64_t candidatePreparationWaitingSinceMs = 0;
        std::int64_t candidatePreparationStatusExpiresAtMs = 0;
        juce::File pendingLibraryOpen;
        std::int64_t libraryOpenRequestedAt = 0;
        std::atomic<bool> libraryReceived { false }, libraryOnline { false };
        std::atomic<bool> ready { false };
        std::atomic<bool> bSelected { false };
        std::atomic<std::uint64_t> normalReturnToken { 0 }, explicitAReturnToken { 0 };
        // Unique output token binds a once-only deadline to this actual grant.
        // Zero = ordinary/consumed; max = withdrawn before the first valid block.
        static constexpr std::uint64_t withdrawnFirstReattach = UINT64_MAX;
        std::atomic<std::uint64_t> firstReattachBlock { 0 }, reattachAudibleToken { 0 };
        std::atomic<std::int64_t> firstReattachDeadlineNs { 0 };
        static_assert (std::atomic<std::int64_t>::is_always_lock_free
            && std::atomic<std::uint64_t>::is_always_lock_free);
        std::atomic<bool> normalAudible { false };
        std::atomic<bool> normalPageWaiting { false };
        std::atomic<float> normalFadeStep { 1.0f / 240.0f };
        using CopyBuffer = std::array<std::array<float, referenceBlockFrames>, 2>;
        std::unique_ptr<CopyBuffer> normalLiveA = std::make_unique<CopyBuffer>();
        // Audio-thread owned: the previous song during a switch. Allocated with the controller, off the
        // Audio Thread, so the controller stays small enough to be built on a Windows thread's stack.
        std::unique_ptr<CopyBuffer> normalOutgoing = std::make_unique<CopyBuffer>();
        std::uint64_t rtNormalEpoch = 0;
        float rtNormalBlend = 0.0f; // Audio-thread owned.
        NormalPath rtPath, rtOutgoing; // Audio-thread owned.
        float rtSwitchBlend = 0.0f; // Audio-thread owned.
        bool rtSwitchBlending = false; // Audio-thread owned.
        // 曲の切替（新しい PCM・位置・gain の一組）。writing と serial は mappingGeneration の書き込みを挟み、
        // retired は Audio Thread が前の曲を読み終えた番号。作業スレッドはそれまで前の面を閉じない。
        std::atomic<bool> normalSwitchWriting { false };
        std::atomic<std::uint64_t> normalSwitchSerial { 0 }, normalSwitchRetired { 0 };
        void setContentObservationDemand (unsigned bit, bool enabled) noexcept;
        std::atomic<unsigned> contentObservationDemands { 0 }; // 1: view/capture, 2: queued B.
        std::atomic<bool> contentRefreshRequested { false };
        chain_trace::VersionTraceProbe captureTrace; // diagnostic only; never grants capture or rendering
        std::atomic<float> bLinearGain { 1.0f };
        std::atomic<bool> trackingEnabled { false };
        std::atomic<double> heldAttenuationDb { 0.0 };
        std::atomic<bool> songsOnly { false };
        std::atomic<int> trackingRampFrames { 2400 };
        TrackingGainRamp rtTrackingRamp; // Audio-thread owned.
        std::atomic<std::uint64_t> auditionEpoch { 1 };
        std::atomic<std::uint64_t> activeAuditionEpoch { 0 };
        std::atomic<std::uint64_t> normalSelectionGeneration { 1 };
        // Audio-thread writer; odd publication spans transport through A observation.
        std::uint64_t rtObservationEpoch = 0;
        bool rtObservationPending = false;
        std::atomic<std::uint64_t> inputObservationGeneration { 0 };
        std::atomic<std::int64_t> latestHostPosition { 0 };
        std::atomic<bool> latestPositionValid { false };
        std::atomic<bool> latestPlaying { false };
        std::atomic<std::uint64_t> transportHeartbeat { 0 };
        std::atomic<std::uint64_t> outsideBlindHeartbeat { 0 }, outsideBlindSession { 0 };
        std::atomic<std::int64_t> cueStart { 0 };
        std::atomic<std::int64_t> cueEnd { 0 };
        std::atomic<bool> cueLoops { false };
        // Kirin OS の公開が鳴っている区間を変えた・外したので A へ戻した理由（表示だけ。次にこの役が鳴り始めたら消す）。
        std::atomic<int> publicationReturn { 0 };
        std::atomic<bool> sampleLocked { false };
        std::atomic<std::uint64_t> mappingGeneration { 0 };
        std::atomic<std::uint64_t> bAudibleConfirmations { 0 };
        std::atomic<std::uint64_t> aAudibleConfirmations { 0 };
        std::atomic<std::int64_t> bHostAnchor { 0 };
        std::atomic<std::int64_t> bSourceAnchor { 0 };
        // FOLLOW A と手のずらし（host の sample）。写像と同じく mappingWriteLock を持ち mappingGeneration の奇数の間に書く。
        std::atomic<bool> followA { false };
        std::atomic<std::int64_t> followOffset { 0 };
        void writeFollowMappingLocked (bool follow, std::int64_t offset, std::optional<float> gain) noexcept;
        void requestFollowPages() noexcept;
        // 対応づけ（cueStart・cueEnd・cueLoops・sampleLocked・起点）を書くのは作業スレッドとメッセージスレッド
        // （restartCueAtPlayhead）。書き手どうしをこの鍵でそろえる。音声スレッドは鍵を取らず mappingGeneration で読む。
        juce::CriticalSection mappingWriteLock;
        std::atomic<std::uint64_t> nextOutputGateToken { 1 };
        std::atomic<std::uint64_t> activeOutputGateToken { 0 };
        std::atomic<std::uint64_t> normalGateReleasePendingToken { 0 };
        std::atomic<std::uint64_t> blindGateReleasePendingToken { 0 };
        std::atomic<bool> auditionReturnPending { false };
        std::atomic<bool> revokeAfterFade { false }, prepareAgain { false };  // prepareAgain：音のスレッドが止めた B・C
        std::atomic<std::uint32_t> revokeFadeStartedMs { 0 };
        DeferredControl outputRetirement;
    };
}
