// Included within KirinHyphaEditor; these are ordinary view actions.
    std::shared_ptr<const hypha::measure_face::auto_comparison::ReadOnlyRun> autoComparisonA;
    std::shared_ptr<const hypha::measure_face::auto_comparison::Curve> autoComparisonCurveA;
    std::uint64_t autoComparisonPair {};
    hypha::measure_face::auto_comparison::Intent autoComparisonIntent() const;
    void showAutoComparison (bool pin, const hypha::measure_face::auto_comparison::Intent&, std::uint64_t mode, std::uint64_t pair);
    void appendAutoComparisonMenu (juce::PopupMenu&, int pin, int compare) const;
