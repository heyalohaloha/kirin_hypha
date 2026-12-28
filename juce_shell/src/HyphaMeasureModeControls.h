// Included once from the measure_face namespace in HyphaMeasurePainter.cpp.
void attachControls (juce::Component& view, juce::TextButton& a, juce::TextButton& s, juce::TextButton& g)
{
    a.setComponentID ("measure-auto"); s.setComponentID ("measure-sound"); g.setComponentID ("measure-signal");
    for (auto* b : { &a, &s, &g })
    {
        b->setRadioGroupId (24016, juce::dontSendNotification);
        b->setClickingTogglesState (true);
        b->onClick = [&view] { view.repaint(); };
        view.addChildComponent (*b);
    }
    a.setToggleState (true, juce::dontSendNotification);
}

void layoutControls (juce::Rectangle<int> body, bool visible, juce::TextButton& a, juce::TextButton& s, juce::TextButton& g)
{
    const auto setup = i18n::tr ("Leave playback stopped. Use one quiet measurement track with PRE before POST.")
        + "\n" + i18n::tr ("Logic: use an empty software instrument track, not Stereo Out. In other DAWs, use a track that processes while stopped.");
    const auto automatic = i18n::tr ("AUTO runs a series of tests and gathers the results.") + "\n" + setup
        + "\n" + i18n::tr ("Wait for Start to be enabled, then press it once.");
    const auto signal = i18n::tr ("SIGNAL measures the selected test.") + "\n" + setup
        + "\n" + i18n::tr ("Choose a test. Press Start when it is enabled.");
    a.setTooltip (automatic);
    g.setTooltip (signal);
    a.setDescription (automatic);
    g.setDescription (signal);
    const auto sound = i18n::tr ("SOUND compares the same 400 ms of playback. No test tone.")
        + "\n" + i18n::tr ("Play a passage through PRE and POST in the DAW.");
    s.setTooltip (sound);
    s.setDescription (sound);
    auto row = body.reduced (8).removeFromTop (26);
    row = row.removeFromRight (modeControlWidth (row.getWidth()));
    const auto width = row.getWidth() / 3;
    for (auto* b : { &a, &s, &g })
    {
        b->setBounds (row.removeFromLeft (width).reduced (1, 0));
        b->setVisible (visible);
    }
}
