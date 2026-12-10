#include "HyphaMeasurePainter.h"

namespace hypha::measure_face
{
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
    auto row = body.reduced (8).removeFromTop (26);
    row = row.removeFromRight (juce::jmin (210, row.getWidth()));
    const auto width = row.getWidth() / 3;
    for (auto* b : { &a, &s, &g })
    {
        b->setBounds (row.removeFromLeft (width).reduced (1, 0));
        b->setVisible (visible);
    }
}

void paint (juce::Graphics& g, juce::Rectangle<int> body, bool sound, bool signal)
{
    auto area = body.reduced (8);
    area.removeFromTop (32);
    if (area.isEmpty()) return;
    g.setColour (juce::Colour { 0xff201e1b });
    g.fillRoundedRectangle (area.toFloat(), 5.0f);
    g.setColour (juce::Colour { 0xff756c5c });
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 5.0f, 1.0f);
    const auto mode = selectedMode (sound, signal);
    const auto* name = mode == Mode::sound ? "SOUND" : mode == Mode::signal ? "SIGNAL" : "AUTO";
    g.setColour (juce::Colour { 0xffeee5d6 });
    g.setFont (14.0f);
    g.drawFittedText (name, area.removeFromTop (24).reduced (8, 0), juce::Justification::centredLeft, 1);
    g.drawFittedText ("NO RESULT", area, juce::Justification::centred, 1);
}
}
