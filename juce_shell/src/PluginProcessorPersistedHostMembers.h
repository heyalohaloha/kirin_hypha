    // Persisted identity (4 keys) + POST pair target, round-tripped via get/setState as a
    // JUCE-native XML chunk. Source of truth for the chunk; synced from the FFI at enable
    // (B-070/B-072 enableWritesNow). Empty until restored or generated.
    juce::String persistInstanceId, persistProjectUuid, persistDawSessionUuid, persistName;
    juce::String persistPairName;                      // POST pair target (B-072)
    // HyphaSavedStateWait.h, message thread only: -1 not asked yet, else whether macOS runs this Audio Unit apart.
    int isolatedAudioUnit = -1;
    double savedStateWaitSinceMs = 0.0, savedStateWindowSinceMs = 0.0;
    bool savedStateMayStillArrive();                   // the enable poll holds back an ID of its own meanwhile
    juce::String hostTrackDisplayName;                 // message-thread only; never persisted
    hypha::watch::Windows watchWindows;
    juce::String persistPairInstanceId;                // exact PRE target; survives DAW restart
    juce::String persistPairProjectHash;               // exact PRE shelf; no cross-format guess
    std::atomic<bool> persistShortTermLoudness { false }; // display-only M/S choice; legacy default M
    std::atomic<int>  cachedLicenseCode { 2 };         // live non-RT entitlement cache (0=Os)
    std::atomic<bool> lastPlaying { false };           // B-054: transport playing (POST pair lock during playback)
    mutable std::atomic<HostTransportReport> lastHostTransport { HostTransportReport::absent };
    mutable std::atomic<bool> lastHostRecording { false }; // DAW record flag; display-only
    mutable std::atomic<std::uint64_t> hostProcessHeartbeat { 0 }; // rejects stale flags
    mutable std::atomic<std::uint64_t> stoppedPeakHostNanos { 0 }; // POST UI: explicit host witness only
    std::atomic<bool> lastMeasurementTimelineActive { false }; // Watch MAX pass clock (AU render fallback)
