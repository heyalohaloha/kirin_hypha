// Included in KirinHyphaEditor: the single explicit rebind offered when the selected PRE is gone.
    std::optional<KirinHyphaProcessorBase::MissingPairRepair> missingPairRepair, missingPairRepairPending;
    double nextMissingPairRepairPoll {};
    void refreshMissingPairRepair (const KirinObservatoryFrame*);
    bool offerMissingPairRepair (juce::String& footerText, bool recordBanner);
    void handleFooterAction();
