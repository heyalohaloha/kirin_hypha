// Internal implementation fragment; included at its original scope.
    void paintHeader (juce::Graphics&, const ShellLayout&);
    void paintFooter (juce::Graphics&, const ShellLayout&);
    juce::String footerStatusText() const;
    void repaintFooterIfChanged (const juce::String& previous);
    int statusStripHeight (bool withNotice = true) const;
    void layoutFooterActions (juce::Rectangle<int>);
    int footerButtonWidth (const juce::String& text) const;
    void placeFooterButtons (const juce::Array<juce::Button*>&, const juce::Array<int>& minimumWidths,
                             juce::Rectangle<int>);
    void configureComparisonEntries();
    bool layoutLiveCompareFooter (juce::Rectangle<int>);
    bool layoutHeldAttenuation (juce::Rectangle<int>);
