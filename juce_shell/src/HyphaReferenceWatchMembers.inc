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
    struct ReferenceWatchMetersSent
    {
        std::shared_ptr<const hypha::reference_audition::ReferenceWatchMeterReceipt> receipt;
        KirinHypha* handle = nullptr;
        std::uint64_t engine = 0, revision = 0;
        bool published = false;
    };
    ReferenceWatchMetersSent referenceWatchMetersSent; // protected by the existing handleLock
    void clearReferenceWatchMetersLocked() noexcept;
    void stageReferenceWatchMetersLocked(const hypha::reference_audition::Snapshot*, std::uint64_t);
    void stageReferenceSeriesWatch (const hypha::reference_ui::State*, const hypha::reference_audition::Snapshot*,
                                    const void* editor, uint8_t versionGroup = 0,
                                    const hypha::reference_audition::VisualViewChoice* selection = nullptr,
                                    const KirinWatchReferenceVersionStateV1* versionState = nullptr);
    struct ReferenceWatchSeriesStage
    {
        const void* editor = nullptr;
        uint64_t engine = 0, snapshot = 0;
        juce::String key, selectionKey;
        double observedAt = 0.0, capturedAt = 0.0, groupStartedAt = 0.0;
        uint8_t requestedGroup = 0;
        std::shared_ptr<const hypha::reference_audition::ReferenceWatchBalance> balance;
        std::shared_ptr<const hypha::reference_audition::ReferenceWatchVersion> version;
        std::optional<KirinWatchReferenceVersionStateV1> versionState;
    };
    struct ReferenceWatchSeriesSent
    {
        KirinHypha* handle = nullptr;
        uint64_t engine = 0, revision = 0, snapshot = 0;
        juce::String key;
        bool balance = false, version = false;
    };
    ReferenceWatchSeriesStage referenceWatchSeriesStage;
    ReferenceWatchSeriesSent referenceWatchSeriesSent; // guarded by handleLock
    uint64_t referenceWatchSnapshot = 0; // message thread
    void clearReferenceWatchOutputsLocked() noexcept;
    void clearReferenceWatchSeriesLocked() noexcept;
    void stageReferenceWatchOutputsLocked (const juce::String& role,
        const hypha::reference_audition::Snapshot*, std::uint64_t revision);
    bool referenceLuAllowed() const;
    void clearReferenceCompareWatch();
    void serviceReferenceLu (const hypha::lu_needle::Facts*, const juce::String& scope = {},
                             std::uint64_t engine = 0, const juce::String& comparisonKey = {},
                             const hypha::reference_audition::Snapshot* runtime = nullptr);
