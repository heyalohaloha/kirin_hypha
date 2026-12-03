        using SwapClock = std::chrono::steady_clock;
        enum class SwapDecision { pending, committed, cancelled, expired, expiredAwaitingObservation };
        struct VReaderSwap
        {
            std::uint64_t serial;
            AudioPages *oldBank, *standby;
            PageRetirementObservation::Ticket reservation;
            DevicePagePreparation::Plan plan;
            SwapClock::time_point deadline;
            RuntimeDevicePageProbe probe;
            bool admitted = false;
            std::optional<DeviceStandbyStage> staged;
            SwapDecision decision = SwapDecision::pending;
            bool superseded = false;
            std::shared_ptr<DevicePagePreparation> worker {};
           #if JUCE_MAC
            std::unique_ptr<revision_detail::DeviceIO> pathReader {};
           #endif
        };
        std::optional<VReaderSwap> vSwap; // Only the controller worker owns the banks.
        std::uint64_t swapSerial = 0, pendingSwap = 0; // pendingSwap is protected by stateLock.
        std::shared_ptr<revision_detail::DeviceReadWindow> pendingReads; // stateLock
        std::atomic<int> versionBlockFrames {0};
        void claimVReaderSwap (SwapClock::time_point);
        void admitVReaderSwap();
        void prepareVReaderSwap();
        bool normalSwapSession (std::uint64_t selection) const;
        using DeviceUse = DevicePagePreparation::Use;
        bool deviceOwnerCurrent (const DevicePagePreparation::Identity&) const noexcept;
        std::uint64_t pressGeneration = 0, failedPress = 0; // stateLock
        bool pressRestoresHeld = false; // stateLock, same ownership ticket as pressGeneration
        const char* versionResumePositionReason() const noexcept;
        AudioPages* discardedBank = nullptr; // worker only
        std::uint64_t discardedOpen = 0;
        bool releaseDiscardedBank();
        std::uint64_t swapNormalGeneration = 0; // stateLock
        bool ownsVReaderSwapLocked() const;
        void cancelVReaderSwapLocked() noexcept;
        bool commitVReaderSwap();
        void serviceVReaderSwap (SwapClock::time_point);
        bool expireVReaderSwap (std::uint64_t, SwapClock::time_point);
        static constexpr bool enableVReaderSwap = true;
        AudioPages::Retirement retireVReaderSwap (std::uint64_t);
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        inline static std::atomic<void (*)()> beforeVSwapBankChangeForTest {nullptr};
       #endif
        friend struct VReaderSwapFixture;
