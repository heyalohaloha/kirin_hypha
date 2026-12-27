// Internal implementation fragment; included at its original scope.
    const Role role;                                   // Pre or Post (selects enable + display name)
    const std::uint32_t runtimePairProcessId;           // run identity only, not persisted
    hypha::local_blind::VST3HostContext nativeHostContext;
    mutable hypha::local_blind::HostClockProbe hostClockProbe;
    hypha::local_blind::LocalBlindProductSession localBlindProductSession;
    hypha::local_blind::LocalBlindCaptureService localBlindCapture;
    hypha::live_compare::ProcessorState liveCompare;
    std::atomic<bool> blindStorageFailed { false };
    std::atomic<std::uint64_t> localBlindProductSerial { 0 };
#if JUCE_DEBUG
    std::atomic<std::uint64_t> localBlindPdcValidationSerial { 0 };
    std::atomic<int> localBlindPdcValidationIssue { 0 };
#endif
    struct HeldTimerPreparation;
    void prepareEngineForHost (double sampleRate, int samplesPerBlock, HeldTimerPreparation* = nullptr);
    bool setReferenceAuditionGate (bool active);  // these two answer the Reference from under its own locks
    bool setVersionBlindExclusion (bool active);
    // engineSwapLock. From the return to A until the Reference has the new engine's format, no audition starts:
    // a press in between would hold the old engine's permission and pages of the old rate.
    bool referenceFormatChanging = false;
    void holdReferenceForFormatChange (bool changing) noexcept;
    void endFormatAttempt (bool releasedHold);
    void publishPreRingForPreparedFormat (bool waitForReaders); // handleLock held
    void retryPreRingPublication();                             // message thread
    // Owner of stopping and restarting the format's services (native prepare, the timer's attempt, the first
    // enable). Taken before handleLock; only tried under the callback fence; the audio thread never takes it.
    juce::CriticalSection formatServicesLock;
    KirinHypha* replaceEngine (KirinHypha* next) noexcept; // handleLock held; swaps the pointer under engineSwapLock
    #include "ProcessorPostAppMembers.h"
    juce::AudioParameterBool* bypassParam = nullptr;   // owned by AudioProcessor (addParameter)
    std::vector<float> interleaveScratch;              // pre-allocated in prepareToPlay (RT-safe; no alloc in processBlock)
    size_t scratchCapacitySamples = 0;                 // B-125: cached interleaveScratch capacity (prealloc-max); processBlock's oversized guard
