// Class members, included once from PluginProcessor.h.
    using SignalEnd = hypha::signal_product::wait_cause::Cause; // why a running take was withdrawn
#if JUCE_MAC
public:
    void kirinAuHostIdentifier (juce::uint32 kind, juce::uint32 rawVersion) noexcept override
    {
        static_assert (std::atomic<juce::uint64>::is_always_lock_free);
        constexpr auto changed = juce::uint64 { 1 } << 63;
        const auto next = (static_cast<juce::uint64> (kind) << 32) | rawVersion;
        juce::uint64 first = 0;
        if (! auHostReport.compare_exchange_strong (first, next, std::memory_order_acq_rel)
            && (first & ~changed) != next)
            auHostReport.fetch_or (changed, std::memory_order_release);
    }
private:
    std::atomic<juce::uint64> auHostReport { 0 };
    juce::uint64 loggedAuHostReport = ~juce::uint64 (0);
#endif
    juce::uint64 productAuHostReport() const noexcept
    {
       #if JUCE_MAC
        return auHostReport.load (std::memory_order_acquire);
       #else
        return 0;
       #endif
    }
   #if defined (KIRIN_HYPHA_U07Q)
public:
    hypha::u07q::Controller qualification;
private:
    hypha::signal_measure::NativeCallback signalMeasureCallback;
   #else
public:
    bool requestProductMeasurement (const hypha::measure_face::ProductRequest&);
    std::uint64_t beginLogicAutoPress (std::uint64_t generation);
    void recordLogicAutoPress (std::uint64_t press, std::uint64_t generation, const char* observation);
    void endLogicAutoControl (std::uint64_t generation, bool release, bool accepted);
    void prepareProductPlan (const hypha::measure_face::SignalSelection&);
    void setAutoContinuation (bool continueList); // continue the stopped list, or start over
    void setStoppedAuMeasurePreparationVisible (bool& lease, bool visible); // editor/message thread
    bool readProductSnapshots (hypha::measure_face::AutoSnapshot&, hypha::measure_face::SignalSnapshot&);
    std::optional<hypha::measure_face::current_item::ViewPoll> readCurrentAutoItemForView (std::uint64_t generation);
    juce::String stoppedMeasurePreparationFeedback() const; // message thread; UI only
    bool stoppedFamilyMissingForCopy() const noexcept; // message thread; UI only
private:
    void serviceProductSignal();
    bool observeProductSignal (hypha::signal_product::EndpointIdentity&, hypha::signal_product::RunSpec&,
                               bool& readingNoise, bool& cubaseGeometryOnly, const char*& reason);
    bool signalReadBusy {}; // this tick failed only because something was busy
    bool signalNameLent {}; // the name of this tick is the registered one, not read again yet
    hypha::signal_product::ReadGrace signalReadGrace;
    void observeLogicAutoPressStatus (const hypha::signal_product::Status&, bool known);
    void retireHostTiming() noexcept;
    template <typename Sample>
    bool fenceDirectHostBypass (juce::AudioBuffer<Sample>&) noexcept;
    hypha::signal_product::ProductEndpoint signalMeasureCallback;
   #if JUCE_MAC
    hypha::signal_product::MacDiagnosticBufferCache localMacSignalDiagnostic; // processor service only
   #endif
    hypha::signal_product::ResultSnapshot productSnapshot;
    std::optional<hypha::measure_face::SignalSelection> productPlan;
    std::uint64_t productRevision = 1, productSnapshotRevision = 1, productRequested = 0;
    std::uint64_t currentAutoViewPollSerial {}; // POST message thread; never reused
    hypha::host_identity::MeasureIdentity productHost;
   #if JUCE_WINDOWS
    hypha::host_identity::FailedProbeCadence productHostRetry; // the processor message timer only
   #endif
    // One exact accepted POST generation. Never made from persisted state or inferred from UI colour.
    std::uint64_t logicAutoPress {}, logicAutoGeneration {};
    unsigned logicAutoStatusSeen {};
    std::uint64_t autoPresentationPress {}, autoPresentationNativeAction {};
    // The run that can continue, and the run the user chose to start over from.
    std::uint64_t autoContinuable {}, autoFreshRun {};
    // The running AUTO press, for the reason it stops. `autoEndSeconds` is fixed when it does.
    std::uint64_t autoEndAction {}, autoEndStarted {};
    std::uint32_t autoEndSeconds {};
    std::uint32_t autoEndLateMs {}; // worst callback gap of the take that ended
    void trackAutoEnd (const hypha::signal_product::Status&, bool present) noexcept;
    void trackSignalEnd (const hypha::signal_product::Status&, bool present) noexcept;
    std::uint64_t signalEndAction {}; // the last SIGNAL press that ran, until a place is found again
    std::uint64_t signalTakeAction {}; // the SIGNAL press whose end is named on the screen
    const char* mutesLeftBlock (const hypha::signal_product::Status&, bool present, bool valid, const char* refused) noexcept;
    void noteAutoEnd (std::uint8_t cause) noexcept;
    void recordAutoEnd() noexcept; // into the saved partial file
    bool takeAutoPoint (const hypha::signal_product::NativeResult&, const hypha::signal_product::HostEvidence&);
    bool concludeAutoStop (bool seen, bool byUser, bool automatic) noexcept;
    std::uint64_t autoRequested {}; // the run the current request asked to continue
    hypha::signal_product::ContinuedList autoContinued;
    std::uint32_t autoListPlan {}; // QUICK or FULL of the list on screen
    // Not the topology number: REAPER's follows the project's change count, so any edit would end the list.
    struct AutoShape { std::uint64_t device {}; std::uint32_t route {}; std::uint8_t wired {};
        bool operator== (const AutoShape& o) const noexcept { return device == o.device && route == o.route && wired == o.wired; } };
    AutoShape autoShapeNow, autoListShape; // route and device now, and of the list on screen
    bool autoContinues() const noexcept
    { return autoContinuable && autoContinuable != autoFreshRun && autoContinuable == productSnapshot.automatic.run; }
    void refreshAutoContinuation (bool running, bool held) noexcept;
    void publishAutoContinuation() noexcept;
    void reopenContinuedAuto() noexcept;
    std::array<std::uint64_t, 3> autoResultStartContext {};
    std::uint64_t autoResultViewRevision {};
    hypha::signal_product::AutoListHold autoListHold; // the list's own stage while SIGNAL uses the snapshot
    bool autoListKept() const noexcept;
    void settleAutoList();
    void sealUnfinishedAuto();
    std::array<std::uint64_t, 3> currentAutoResultContext() const noexcept;
    bool autoResultContextCurrent (bool forView = false) const noexcept;
    bool expireAutoResultContext() noexcept;
    std::uint8_t autoPresentationStage {};
   #endif
    template <typename Sample>
    bool processSignalNative (juce::AudioBuffer<Sample>&, const hypha::HostProcessClock&) noexcept;
    template <typename Sample>
    bool processSignalReleaseOnly (juce::AudioBuffer<Sample>&, SignalEnd, bool offline) noexcept;
    std::optional<hypha::HostProcessClock> signalDoubleClock; // serial Audio Thread
    bool signalFromNativeDouble = false;
    std::uint64_t signalUserPressSequence = 0;
