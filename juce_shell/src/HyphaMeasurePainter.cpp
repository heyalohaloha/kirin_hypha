#include "HyphaMeasurePainter.h"

namespace hypha::measure_face
{
namespace
{
void paintEmptyAuto (juce::Graphics& g, juce::Rectangle<int> panel, const juce::String& caption)
{
    auto room = panel.reduced (8, 4);
    auto header = room.removeFromTop (20);
    g.setColour (juce::Colour { 0xffb9b3aa });
    g.drawFittedText (caption, header, juce::Justification::centredLeft, 1);
    if (room.getWidth() < 175 || room.getHeight() < 70)
    {
        g.drawFittedText ("NO RESULT", room, juce::Justification::centred, 1);
        return;
    }
    auto cards = room.removeFromRight (juce::jmin (152, room.getWidth() / 3)).reduced (4, 0);
    auto plot = room.reduced (4, 2);
    auto scale = plot.removeFromRight (38);
    auto xAxis = plot.removeFromBottom (15);
    auto yAxis = plot.removeFromLeft (42);
    g.drawFittedText ("Hz", xAxis, juce::Justification::centred, 1);
    g.drawFittedText ("dBFS", yAxis, juce::Justification::centredLeft, 1);
    g.drawFittedText ("|Δ| dB", scale.removeFromTop (15), juce::Justification::centred, 1);
    g.drawFittedText ("—", scale, juce::Justification::centred, 1);
    g.setColour (juce::Colour { 0xff554e46 });
    auto canvas = plot.toFloat();
    g.drawRect (canvas);
    for (int i = 1; i < 5; ++i)
    {
        const float portion = static_cast<float> (i) / 5.0f;
        g.drawVerticalLine (juce::roundToInt (canvas.getX() + canvas.getWidth() * portion), canvas.getY(), canvas.getBottom());
        g.drawHorizontalLine (juce::roundToInt (canvas.getY() + canvas.getHeight() * portion), canvas.getX(), canvas.getRight());
    }
    g.setColour (juce::Colour { 0xffd6d0c6 });
    g.drawFittedText ("NO RESULT", plot, juce::Justification::centred, 1);
    const auto rowHeight = cards.getHeight() / 6;
    for (const auto* title : { "RESPONSE", "KNEE", "RATIO", "ATTACK", "RELEASE", "THD+N" })
    {
        auto row = cards.removeFromTop (rowHeight);
        const auto value = row.removeFromRight (14);
        g.drawFittedText (title, row, juce::Justification::centredLeft, 1);
        g.drawFittedText ("—", value, juce::Justification::centred, 1);
    }
}

void paintEmptySignal (juce::Graphics& g, juce::Rectangle<int> panel)
{
    auto room = panel.reduced (8, 4);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    if (room.getWidth() < 195 || room.getHeight() < 85)
    {
        g.drawFittedText ("NO RESULT", room, juce::Justification::centred, 1);
        return;
    }
    auto harmonics = room.removeFromRight (juce::jmin (130, room.getWidth() / 3)).reduced (4, 0);
    g.drawFittedText ("HARMONICS · dBc", harmonics.removeFromTop (18), juce::Justification::centredLeft, 1);
    const auto harmonicHeight = harmonics.getHeight() / 8;
    for (int order = 2; order <= 9; ++order)
    {
        auto row = harmonics.removeFromTop (harmonicHeight);
        const auto value = row.removeFromRight (14);
        g.drawFittedText (juce::String ("H") + juce::String (order), row, juce::Justification::centredLeft, 1);
        g.drawFittedText ("—", value, juce::Justification::centred, 1);
    }
    auto headers = room.removeFromTop (18).reduced (4, 0);
    auto difference = headers.removeFromRight (42);
    g.drawFittedText ("RESPONSE · PRE / POST dBFS", headers, juce::Justification::centredLeft, 1);
    g.drawFittedText ("Δ dB", difference, juce::Justification::centredRight, 1);
    g.drawFittedText ("Hz", room.removeFromBottom (14), juce::Justification::centred, 1);
    const auto plot = room.reduced (4, 2);
    g.setColour (juce::Colour { 0xff554e46 });
    g.drawRect (plot.toFloat());
    g.setColour (juce::Colour { 0xffd6d0c6 });
    g.drawFittedText ("NO RESULT", plot, juce::Justification::centred, 1);
}

void paintEmptySound (juce::Graphics& g, juce::Rectangle<int> panel)
{
    auto room = panel.reduced (8, 4);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    if (room.getWidth() < 180 || room.getHeight() < 85)
    {
        g.drawFittedText ("NO RESULT", room, juce::Justification::centred, 1);
        return;
    }
    auto history = room.removeFromTop (room.getHeight() / 3);
    g.drawFittedText ("6 s HISTORY", history.removeFromTop (16), juce::Justification::centredLeft, 1);
    g.setColour (juce::Colour { 0xff554e46 });
    g.drawRect (history.toFloat().reduced (1.0f));
    room.removeFromTop (4);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    auto row = room.removeFromTop (18);
    g.drawFittedText ("PRE / POST · dBFS", row.removeFromLeft (row.getWidth() * 2 / 3), juce::Justification::centredLeft, 1);
    g.drawFittedText ("Δ dB  —", row, juce::Justification::centredRight, 1);
    g.drawFittedText ("NO RESULT", room, juce::Justification::centred, 1);
}
}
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

void paint (juce::Graphics& g, juce::Rectangle<int> body, bool sound, bool signal, const juce::String& caption)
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
    if (mode == Mode::automatic) paintEmptyAuto (g, area, caption);
    else if (mode == Mode::signal) paintEmptySignal (g, area);
    else paintEmptySound (g, area);
}
}
