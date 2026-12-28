        struct AuditionEventSession
        {
            RuntimeEventContext context;
            juce::String runId;
            juce::String startedEventId;
            juce::String completedEventId;
            std::uint64_t bConfirmationBaseline = 0;
            std::uint64_t aConfirmationBaseline = 0;
            std::int64_t startedAtMs = 0, completedAtMs = 0, retryAtMs = 0;
            int retries = 0;
            bool returnRequested = false;
            bool startWritten = false;
        };

        struct BlindEventSession
        {
            RuntimeEventContext context;
            std::uint64_t sessionSequence = 0;
            juce::String startedEventId;
            juce::String completedEventId;
            std::int64_t startedAtMs = 0;
            std::int64_t completedAtMs = 0, retryAtMs = 0;
            int retries = 0;
            juce::String runtimeFingerprint;
            juce::var trialStart;
            juce::var trialCompleted;
            bool startWritten = false;
            bool completionPending = false;
        };
