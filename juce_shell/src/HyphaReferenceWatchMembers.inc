    void stageReferenceCompareWatch (const hypha::reference_ui::State*, const hypha::reference_audition::Snapshot*, const void* editor);
    struct ReferenceLuStamp { std::uint64_t engine = 0, revision = 0; KirinHypha* handle = nullptr; juce::String key; };
    ReferenceLuStamp referenceLuStamp; // guarded by handleLock
    std::uint64_t referenceLuRevision = 0; bool referenceLuRetirePending = false; // message thread
    struct ReferenceCompareStage
    {
        const void* editor = nullptr;
        juce::String key;
        double stagedAtMs = 0.0;
        std::uint64_t engine = 0;
        std::uint8_t scope = 0, level = 0;
        std::array<double, 37> values {};
    };
    ReferenceCompareStage referenceCompareStage; // message thread only
    bool referenceComparePendingClear = false;
    bool referenceLuAllowed() const;
    void clearReferenceCompareWatch();
    void serviceReferenceLu (const hypha::lu_needle::Facts*, const juce::String& scope = {},
                             std::uint64_t engine = 0, const juce::String& comparisonKey = {});
