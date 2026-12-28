    // --- B-102: POST broadcast (All Stop) + candidate enumeration (new↔new) -----
    struct PreCandidate { juce::String instanceId; juce::String name; bool hasName = false; juce::String hostName; int chainPosition = -1; };
    struct PostPairClaim
    {
        juce::String instanceId;
        juce::String pairPreName;
        bool hasPairPreName = false;
        juce::String pairedPreInstanceId;
        bool hasPairedPreInstanceId = false;
    };
    void stopAll();                                       // FFI kirin_hypha_stop_all (broadcast + self stop)
    hypha::pair_preview::Ticket createPairPreview() const;
    bool pairPreviewMatches (const KirinPairPreview*) const;
    bool automaticPairNeedsService() const;
    void noteFailedManualPair (const juce::String& instanceId); // a pressed PRE vanished: no other automatic pair
    void inhibitAutomaticPair() noexcept { automaticPair.inhibited.store (true, std::memory_order_release); } // the user chose
    KirinPairCandidateResult tryAutomaticPair (const KirinPairPreview*, const KirinPairPreviewValue&, bool* manualTrackChoice = nullptr);
    juce::Array<PreCandidate> enumeratePreCandidates (bool* complete = nullptr) const; juce::Array<PreCandidate> enumeratePreCandidatesForMenu (bool* complete = nullptr) const;
    void applyPublishedTrackNames (juce::Array<PreCandidate>&) const; void arrangePreCandidatesForMenu (juce::Array<PreCandidate>&) const; // menu wording only
    juce::Array<PostPairClaim> enumeratePostPairClaims (bool* complete = nullptr) const; // FFI kirin_hypha_enumerate_post_pair_claims
    using MissingPairRepair = hypha::pair_repair::Offer;
    std::optional<MissingPairRepair> missingPairRepairOffer() const;
    bool repairMissingPair (const MissingPairRepair& expected);
