// Included inside HyphaObservatoryView; used by the editor's message thread.
    // Changes when the MEASURE panel's heading or its button row may read differently.
    juce::String measureHeadingKey() const
    {
        const auto& a = measurement.automatic;
        const auto& s = measurement.signal;
        juce::String key = measurement.disabledReason + "|" + measurement.shortReason + "|" + measurement.nextStartReason
            + "|" + measurement.pathState + "|" + a.status + "|" + s.status + "|" + measureStatusCaption + "|" + measureLiveSummary;
        key << "|" << juce::String (a.revision) << " " << int (a.stage) << " " << int (s.viewingPlan) << int (s.takeInterrupted) << " " << int (s.endCause)
            << " " << juce::String (s.selection.plan) << " " << int (s.results.size())
            << " " << (s.results.empty() ? juce::String() : juce::String (s.results.front().revision))
            << " " << int (displayedMeasureMode) << int (measureSoundSnapshot.count != 0) << int (measureAbPresented)
            << int (measureDisclosureBlocked) << " " << juce::String (measureFileToken);
        return key;
    }
