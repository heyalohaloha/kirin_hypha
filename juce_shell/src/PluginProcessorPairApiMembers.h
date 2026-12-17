    // --- B-102: POST broadcast (All Keep / All Stop) + candidate enumeration (new↔new) -----
    struct PreCandidate { juce::String instanceId; juce::String name; bool hasName = false; juce::String hostName; int chainPosition = -1; };
    struct PostPairClaim
    {
        juce::String instanceId;
        juce::String pairPreName;
        bool hasPairPreName = false;
        juce::String pairedPreInstanceId;
        bool hasPairedPreInstanceId = false;
    };
    bool keepAll (std::optional<std::uint64_t> ticket = {}, bool resume = false); // a stale ticket starts nothing
    bool allKeepTailPending() const;
    void stopAll();                                       // FFI kirin_hypha_stop_all (broadcast + self stop)
    hypha::pair_preview::Ticket createPairPreview() const;
    bool pairPreviewMatches (const KirinPairPreview*) const;
    bool automaticPairNeedsService() const;
    void noteFailedManualPair (const juce::String& instanceId); // a pressed PRE vanished: no other automatic pair
    void inhibitAutomaticPair() noexcept { automaticPair.inhibited.store (true, std::memory_order_release); } // the user chose
    KirinPairCandidateResult tryAutomaticPair (const KirinPairPreview*, const KirinPairPreviewValue&, bool* manualTrackChoice = nullptr);
    juce::Array<PreCandidate> enumeratePreCandidates() const; juce::Array<PreCandidate> enumeratePreCandidatesForMenu() const;
    juce::Array<PostPairClaim> enumeratePostPairClaims() const; // FFI kirin_hypha_enumerate_post_pair_claims
    int keepReadyCount() const;                               // FFI kirin_hypha_count_keep_ready (egui n_ready)
