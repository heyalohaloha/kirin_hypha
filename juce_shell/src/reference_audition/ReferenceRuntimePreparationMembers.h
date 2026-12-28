        struct Configuration
        {
            RuntimeIdentity identity;
            double sampleRate = 0.0;
            int channels = 0;
            std::uint64_t generation = 0;
        };

        struct RequestedSelection
        {
            juce::String presetId;
            juce::String checkId;
            juce::String candidateId;
            juce::String cueId;
            std::uint64_t generation = 0;
        };

        struct PreparedNormalSelection
        {
            std::uint64_t auditionEpoch = 0;
            std::uint64_t selectionGeneration = 0;
            float linearGain = 1.0f;
            double appliedGainDb = 0.0;
            double aIntegratedLoudness = 0.0;
            double aMaximumTruePeakDbtp = 0.0;
            double adjustedBIntegratedLoudness = 0.0;
            double adjustedBMaximumTruePeakDbtp = 0.0;
            double loudnessDeltaBMinusA = 0.0;
            double truePeakDeltaBMinusA = 0.0;
            bool gainLimited = false;
            bool comparisonFallbackOriginal = false;
            TrackingState tracking = TrackingState::none;
            double anchorGainDb = 0.0; // 利用者の MATCH の gain。追従はここから ±6 dB まで（戻すときも同じ値）
            double peakShortfallDb = 0.0;  // 上限で届かない量
            double rangeShortfallDb = 0.0; // MATCH の幅で残る差（正：A より小さい、負：大きい）
            double requiredGainDb = 0.0;   // 上限が無ければ掛ける gain（A を下げる申し出の量）
            bool valid = false;
            std::optional<std::chrono::steady_clock::time_point> reattachDeadline;
            juce::String reattachPublicationHash;
            std::optional<std::uint64_t> reattachAudibleGate;
        };

        struct MatchLevels { double loudness = 0.0, peak = 0.0; bool converted = false; };
        MatchLevels matchLevels (const RuntimeSource&, bool cueLevel, double cueLoudness, double cuePeak, double loudnessOffset) const noexcept;
        MatchLevels matchLevelsFor (bool follow, const RuntimeSource&, bool cueLevel, double cueLoudness, double cuePeak,
                                    double loudnessOffset) const noexcept;
        TrackingState trackingFor (const juce::String& comparisonMode, bool follow) const noexcept;
        enum class ModeMatch { matched, unchanged, failed };  // 流し方を替える時の MATCH（unchanged：元の音量・合わせない役）
        ModeMatch matchForMode (bool follow, double aLoudness, double aSessionPeakDbtp, PreparedNormalSelection&) const noexcept;
        MatchFailure requiredMatchGain (const juce::String& mode, const MatchLevels&, double aLoudness, double aPeak, double& requiredGain) const noexcept;
        bool matchedSelection (const juce::String& mode, double requiredGain, const MatchLevels&, double aLoudness, double aPeak,
                               PreparedNormalSelection&, MatchFailure&) const noexcept;
        void applyPreparedFactsLocked (const PreparedNormalSelection&) noexcept;

        // V を鳴らしたまま確かめた、新しい Version の位置。替えた後に同じ A の窓を探し直さない。
        // 探すのは別の thread（作業スレッドを止めると A の窓を受け取れず、窓が消えて探し直しになる）。
        struct StagedVersionPosition
        {
            std::shared_ptr<const RuntimeACaptureAudio> capture;
            std::shared_ptr<const RuntimeContentAlignment> match;
            std::future<RuntimeContentAlignment> search;
        };
        // 鳴っている間の定期の位置の確かめ。これも別の thread で探し、終わるまで今の写像のまま鳴らす。
        struct PositionSearch
        {
            std::shared_ptr<const RuntimeACaptureAudio> capture;
            std::optional<std::int64_t> expected;
            std::future<RuntimeContentAlignment> search;
            juce::String reason;  // 合わなかった理由。次の探索の間も同じ理由を見せる
            bool announced = false;
        };
        // 初めて選ぶ音源の確かめ（file 全体の hash）。数秒かかるので、これも作業スレッドで計算しない。
        struct SourceVerification
        {
            juce::String key;
            std::uint64_t generation = 0;
            std::shared_ptr<const RuntimeSource> source;
            std::future<juce::String> check;
        };
        struct WorkspaceSelection
        {
            Configuration configuration;
            RequestedSelection selection;
            Snapshot next;
            RuntimeCandidate candidate;
            RuntimeCue cue;
            RuntimeEventContext event;
            RuntimeSourcePresetReceipt sourceTemplateArtifact;
            std::shared_ptr<const RuntimeSource> source;
            juce::String sourceKey, adoptionKey;
            std::int64_t preparedAtMs = 0;
            AudioPages* stagedBank = nullptr;
            std::uint64_t stagedOpen = 0;
            bool staged = false, returnStarted = false, songEntry = false;
            std::int64_t matchRetryAtMs = 0;  // 新しい曲の MATCH ができない間の次の確かめ
            StagedVersionPosition versionPosition;
        };
        // 押す前に確かめておく曲。音源の全体の hash と private copy を、押した曲より後に 1 曲ずつ進める。
        struct SongPreload
        {
            std::map<juce::String, std::shared_ptr<const RuntimeSource>> held;  // receipt の hash → 確かめ済みの音源
            std::map<juce::String, std::int64_t> retryAtMs;
            std::shared_ptr<const RuntimeSource> source;
            juce::String key;
            std::future<juce::String> check;
            std::int64_t heldBytes = 0, nextScanMs = 0;
        };
        static constexpr size_t preloadSongLimit = 8;
        static constexpr std::int64_t preloadByteLimit = 1024 * 1024 * 1024;
        static constexpr size_t sourceCheckLimit = 2;  // 押下の確かめは同時に 2 本まで。超えた押下は空きを待つ
        struct LiveLevelReading
        {
            double loudness = std::numeric_limits<double>::quiet_NaN();
            double peak = std::numeric_limits<double>::quiet_NaN();
        };
        enum class SongSwitch { notAudible, waiting, switched, refused };
        SongSwitch switchAudibleSong (WorkspaceSelection&, AudioPages&);
        bool serviceSwitchRetirement();
        void serviceSongPreload();
        void startSongPreload (const std::vector<juce::String>&, std::int64_t nowMs);
        void clearSongPreload();
        bool beginSelectionPreparationLocked() noexcept;
        bool holdSelectionForSourceRetry (const juce::String&, bool confirmed = false);
        // stateLock. What macOS refuses (ReferenceSourceAuthority.h).
        mutable std::shared_ptr<const RuntimeSource> watchedSource;
        mutable std::shared_ptr<const revision_detail::Authority> watchedAuthority;
        std::optional<std::uint64_t> refusedChoice;
        bool publishedRefusedLocked() const;
        bool lookRefusedLocked() const;
        bool readRefusedLocked() const;
        bool mayNotBeginLocked() const;
        bool startMayNotBegin(); // the same, and remembered for the answer to this start
        std::atomic<bool> startRefused { false };
        void meetRefusal();
        std::atomic<bool> formatHeld { false }; // the processor is building the engine for another format
        bool sourceRefusedLocked() const;
        RefusalMark refusalMarkLocked() const;
        // For refusalMarkLocked(): the song last published or refused, and the choice it answered.
        mutable std::shared_ptr<const revision_detail::Authority> markedSong;
        mutable std::uint64_t markedChoice = 0;
        void markSongLocked (const RuntimeSource*, std::uint64_t choice) const;
        void clearPreparedWorkspace (bool transferring = false);
        bool servicePreparedWorkspace (const Configuration&);
        bool stagedVersionReady (WorkspaceSelection&, AudioPages&);
        std::future<RuntimeContentAlignment> searchAlignment (std::shared_ptr<const RuntimeACaptureAudio>, std::shared_ptr<const RuntimeSource>,
                                                              std::shared_ptr<const RuntimeDetailedMeasurement>, std::optional<std::int64_t>, chain_trace::VersionSearch);
        void retireVersionSearch (std::future<RuntimeContentAlignment>&);
        void retirePositionSearch();
        bool finishPositionSearch (const std::shared_ptr<const RuntimeACaptureAudio>&, const std::shared_ptr<const RuntimeSource>&,
                                   const std::shared_ptr<const RuntimeDetailedMeasurement>&, std::optional<std::int64_t>, RuntimeContentAlignment&);
        bool positionSearchJustFinished();
        juce::String verifySourceBehindWorker (std::shared_ptr<const RuntimeSource>&, const juce::String& key,
                                               std::uint64_t generation, bool freshAttempt, const RuntimeCue&);
        bool verifyingSource (std::uint64_t generation) const;
        size_t sourceChecksInFlight();
        bool sourceCheckSlotFreed();
        void retireSourceVerification();
        void finishWorkspaceSelection (WorkspaceSelection, const PreparedNormalSelection* audible = nullptr);
        std::shared_ptr<const RuntimeSource> loadVerifiedSelectionSource (const RuntimeCandidate&, const RuntimeCue&, const RequestedSelection&, std::uint64_t configuration, Snapshot&, std::int64_t);
        void prepareDeferredLu (const RuntimeWorkspace&, const RuntimeCandidate&, const RuntimeCue&,
                                int hostChannels, std::int64_t nowMs, Snapshot&);
        juce::String deferredLuKey; // Worker only.
        std::optional<Snapshot::DeferredLu> deferredLuReadout;
        std::int64_t deferredLuRetryAtMs = 0;
        enum class PreparedLevel { none, loudness, peak };
        struct PreparedReturn
        {
            std::uint64_t generation = 0;
            int windowBlocks = 0;
            PreparedLevel level = PreparedLevel::none;
            bool pending = false, available = false;
        };

        struct SuspendedVersionSelection
        {
            ReferenceVersionReattachIntent intent;
            PreparedNormalSelection facts; // Actual gain, never an old reader or output permit.
            std::uint64_t configurationGeneration;
            double approvedAttenuationDb;
            bool wasBlind;
            ReferenceSessionIdentity blindSession;
            juce::String formerPath;
        };
        // Only an accepted omission may pause a Version trial without completing it.
        std::atomic<std::uint64_t> blindOwnerSafety { 0 };
        std::atomic<bool> blindOwnerCommitPending { false }; // no trial audio until owner publishes its matching receipt
        std::atomic<bool> versionBlindWaiting { false };
        std::optional<SuspendedVersionSelection> versionReattachIntent; // stateLock, control only
        void noteVersionPublicationForReattach (const Configuration&, const RequestedSelection&,
                                               const RuntimeWorkspaceLoadResult&);
        void serviceVersionReattachObservation (const Configuration&, const RequestedSelection&, const RuntimeWorkspaceLoadResult&);
        void observeVersionRemount (const Configuration&, const RequestedSelection&, const RuntimeWorkspaceLoadResult&,
                                    const RuntimeCandidate&, const RuntimeSource&);
        void rememberVersionMount (const RuntimeSource&);
        void observeVersionMountAbsence (const Configuration&, const RequestedSelection&);
        juce::String versionMountSourcePath, versionMountSourceDevice; // worker only
        ReferenceMountObservation versionMount; // worker only, copied into intent at omission
        bool verifiedBlindReattach (const RuntimeCandidate&, const RuntimeSource&, std::int64_t) const;
        void bindVerifiedReattachedVersionLocked();
        void refreshReattachPublicationLocked (const Snapshot&, const RuntimeSource&);
        void cancelBlindReattachLocked() noexcept;
        std::optional<juce::String> servicePrivateReattach (const RuntimeCandidate&, const RuntimeSource&, std::uint64_t,
                                                           const juce::String& proofKey);
        juce::String reattachProofKey;
        std::uint64_t reattachStartStamp = 0, reattachAdoptedStamp = 0;
        std::shared_future<PrivateReattachCopy> reattachCopyCheck;
        std::chrono::steady_clock::time_point reattachProofDeadline {};
        std::shared_ptr<std::atomic<bool>> reattachCopyCancelled; // stateLock
        bool endReattachForManualSelectionLocked (std::uint64_t);
        std::optional<std::uint64_t> blindReattachAlignment; // worker only, current publication
        bool versionReplacementOpened = false; // worker only, reset at omission
        std::shared_ptr<revision_detail::DeviceReadWindow> versionReattachReads; // stateLock
        juce::String openReattachBank (std::shared_ptr<const RuntimeSource>, const Configuration&);
        bool versionPublicationFresh = false; // worker only; retainedPrevious never authorizes output
        juce::String freshVersionPublicationHash; // stateLock; empty for retained/unavailable
        std::uint64_t reattachNeedsManualGeneration = 0; // stateLock
        bool verifiedNormalReattach (const RuntimeCandidate&, const RuntimeSource&, std::int64_t) const;
