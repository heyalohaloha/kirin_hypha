    Consumer consumer;
    GainRamp preLevel;
    std::unique_ptr<float[]> left, right;
    int capacity = 0, fadeFrames = 240;
    float weight = 0.0f; std::uint64_t blindPostCommand = 0; // RT: previous fully settled POST in this Blind
    std::unique_ptr<std::atomic<float>[]> history;
    std::int64_t historyFrames = 0;
    std::atomic<std::int32_t> historyBlockFrames { 0 };
    std::atomic<std::int64_t> historyStart { 0 }, historyEnd { 0 }, matchOffset { 0 };
    std::atomic<std::int64_t> projectRunStart { 0 }, projectOffset { 0 };
    std::atomic<bool> projectKnown { false };
    std::atomic<bool> matchOffsetValid { false };
    RendererAlignment alignment;
    std::atomic<std::uint64_t> historySequence { 0 }, historyProof { 0 }, historyPreRun { 0 }, historyPreClock { 0 }, historyCompensationProof { 0 };
