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
    const auto setup = i18n::tr ("For test signals: one empty audio track, PRE before POST. Check routing and keep the DAW stopped");
    a.setTooltip (setup);
    g.setTooltip (setup);
    a.setDescription (setup);
    g.setDescription (setup);
    const auto sound = i18n::tr ("SOUND observes playback. It does not send a test signal");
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
