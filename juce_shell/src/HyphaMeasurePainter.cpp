#include "HyphaMeasurePainter.h"
#include "HyphaTextStyle.h"
#include <cmath>

namespace hypha::measure_face
{
namespace
{
using typography::TextRole;

void drawLabel (juce::Graphics& g, const presentation::Context& context, TextRole role,
                const juce::String& text, juce::Rectangle<int> bounds,
                juce::Justification justification, int lines = 1)
{
    g.setFont (labelFont (context, role, typography::Composition::visualization));
    text_style::drawLines (g, text, bounds, justification, lines);
}

void paintEmptyAuto (juce::Graphics& g, juce::Rectangle<int> panel,
                     const presentation::Context& context, const juce::String& caption)
{
    auto room = panel.reduced (8, 4);
    auto header = room.removeFromTop (20);
    g.setColour (juce::Colour { 0xffb9b3aa });
    drawLabel (g, context, TextRole::status, caption, header, juce::Justification::centredLeft);
    if (room.getWidth() < 175 || room.getHeight() < 70)
    {
        drawLabel (g, context, TextRole::status, "NO RESULT", room, juce::Justification::centred);
        return;
    }
    auto cards = room.removeFromRight (juce::jmin (152, room.getWidth() / 3)).reduced (4, 0);
    auto plot = room.reduced (4, 2);
    auto scale = plot.removeFromRight (38);
    auto xAxis = plot.removeFromBottom (15);
    auto yAxis = plot.removeFromLeft (42);
    drawLabel (g, context, TextRole::axis, "Hz", xAxis, juce::Justification::centred);
    drawLabel (g, context, TextRole::axis, "dBFS", yAxis, juce::Justification::centredLeft);
    drawLabel (g, context, TextRole::axis, juce::String::fromUTF8 (u8"|Δ| dB"), scale.removeFromTop (15),
               juce::Justification::centred);
    drawLabel (g, context, TextRole::readout, juce::String::fromUTF8 (u8"—"), scale, juce::Justification::centred);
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
    drawLabel (g, context, TextRole::status, "NO RESULT", plot, juce::Justification::centred);
    const auto rowHeight = cards.getHeight() / 6;
    for (const auto* title : { "RESPONSE", "KNEE", "RATIO", "ATTACK", "RELEASE", "THD+N" })
    {
        auto row = cards.removeFromTop (rowHeight);
        const auto value = row.removeFromRight (14);
        drawLabel (g, context, TextRole::legend, title, row, juce::Justification::centredLeft);
        drawLabel (g, context, TextRole::readout, juce::String::fromUTF8 (u8"—"), value, juce::Justification::centred);
    }
}

void paintEmptySignal (juce::Graphics& g, juce::Rectangle<int> panel,
                       const presentation::Context& context)
{
    auto room = panel.reduced (8, 4);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    if (room.getWidth() < 195 || room.getHeight() < 85)
    {
        drawLabel (g, context, TextRole::status, "NO RESULT", room, juce::Justification::centred);
        return;
    }
    auto harmonics = room.removeFromRight (juce::jmin (130, room.getWidth() / 3)).reduced (4, 0);
    drawLabel (g, context, TextRole::legend, juce::String::fromUTF8 (u8"HARMONICS · dBc"), harmonics.removeFromTop (18),
               juce::Justification::centredLeft);
    const auto harmonicHeight = harmonics.getHeight() / 8;
    for (int order = 2; order <= 9; ++order)
    {
        auto row = harmonics.removeFromTop (harmonicHeight);
        const auto value = row.removeFromRight (14);
        drawLabel (g, context, TextRole::legend, juce::String ("H") + juce::String (order), row,
               juce::Justification::centredLeft);
        drawLabel (g, context, TextRole::readout, juce::String::fromUTF8 (u8"—"), value, juce::Justification::centred);
    }
    auto headers = room.removeFromTop (18).reduced (4, 0);
    auto difference = headers.removeFromRight (42);
    drawLabel (g, context, TextRole::legend, juce::String::fromUTF8 (u8"RESPONSE · PRE / POST dBFS"), headers,
               juce::Justification::centredLeft);
    drawLabel (g, context, TextRole::axis, juce::String::fromUTF8 (u8"Δ dB"), difference,
               juce::Justification::centredRight);
    drawLabel (g, context, TextRole::axis, "Hz", room.removeFromBottom (14), juce::Justification::centred);
    const auto plot = room.reduced (4, 2);
    g.setColour (juce::Colour { 0xff554e46 });
    g.drawRect (plot.toFloat());
    g.setColour (juce::Colour { 0xffd6d0c6 });
    drawLabel (g, context, TextRole::status, "NO RESULT", plot, juce::Justification::centred);
}

void strokeSoundLine (juce::Graphics& g, juce::Line<float> segment, bool dashed)
{
    if (dashed)
    {
        const float pattern[] { 4.0f, 3.0f };
        g.drawDashedLine (segment, pattern, 2, 1.3f);
    }
    else g.drawLine (segment, 1.3f);
}

void paintSound (juce::Graphics& g, juce::Rectangle<int> panel,
                 const presentation::Context& context, const KirinMeasureSoundView& view,
                 const juce::String& missing)
{
    auto room = panel.reduced (8, 4);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    if (view.count == 0 || view.count > KIRIN_MEASURE_SOUND_POINTS)
    {
        drawLabel (g, context, TextRole::status, missing, room, juce::Justification::centred, 2);
        return;
    }
    if (room.getWidth() < 180 || room.getHeight() < 85)
    {
        drawLabel (g, context, TextRole::status, "Enlarge the window to see the SOUND plot",
                   room, juce::Justification::centred, 2);
        return;
    }
    constexpr int legendHeight = 16;
    constexpr int timeAxisHeight = 15;
    const auto trendHeight = room.getHeight() - 2 * legendHeight - timeAxisHeight;
    auto loudnessLegend = room.removeFromTop (legendHeight);
    auto main = room.removeFromTop (trendHeight * 2 / 3);
    auto deltaLegend = room.removeFromTop (legendHeight);
    auto timeAxis = room.removeFromBottom (timeAxisHeight);
    auto delta = room;
    const auto line = [&] (juce::Rectangle<int> box, auto value, double lo, double hi,
                           juce::Colour colour, bool dashed)
    {
        const juce::Graphics::ScopedSaveState scopedState (g);
        if (! g.reduceClipRegion (box)) return false;
        g.setColour (colour);
        juce::Point<float> previous;
        double previousTime = 0.0;
        bool present = false, drawn = false;
        for (uint32_t i = 0; i < view.count; ++i)
        {
            const auto& item = view.points[i];
            const auto t = item.seconds_before_cutoff;
            const auto y = value (item);
            if (! std::isfinite (t) || ! std::isfinite (y) || t < 0.0 || t > 6.0 || y < lo || y > hi)
            {
                present = false;
                continue;
            }
            const auto point = juce::Point<float> {
                box.getX() + float (1.0 - t / 6.0) * float (box.getWidth() - 1),
                box.getY() + float ((hi - y) / (hi - lo)) * float (box.getHeight() - 1)
            };
            if (present && previousTime > t && previousTime - t <= 0.17)
                strokeSoundLine (g, juce::Line<float> { previous, point }, dashed);
            else
                g.fillEllipse (point.x - 1.4f, point.y - 1.4f, 2.8f, 2.8f);
            present = drawn = true;
            previous = point;
            previousTime = t;
        }
        return drawn;
    };
    const auto preColour = COL_SPECTRUM_PRE;
    const auto postColour = COL_SPECTRUM_POST;
    const auto deltaColour = COL_SPECTRUM_DELTA;
    const auto legend = [&] (juce::Rectangle<int> bounds, const juce::String& name,
                              juce::Colour colour, bool dashed)
    {
        const auto sample = bounds.removeFromLeft (23).reduced (2, 0).toFloat();
        g.setColour (colour);
        const juce::Line<float> mark { { sample.getX(), sample.getCentreY() },
                                       { sample.getRight(), sample.getCentreY() } };
        strokeSoundLine (g, mark, dashed);
        g.setColour (juce::Colour { 0xffd6d0c6 });
        drawLabel (g, context, TextRole::legend, name, bounds, juce::Justification::centredLeft);
    };
    legend (loudnessLegend.removeFromLeft (55), "PRE", preColour, true);
    legend (loudnessLegend.removeFromLeft (61), "POST", postColour, false);
    drawLabel (g, context, TextRole::unit, "LUFS-M", loudnessLegend, juce::Justification::centredRight);
    legend (deltaLegend, juce::String::fromUTF8 (u8"POST − PRE · LU"), deltaColour, false);
    // Use the graph ends, not padded text, to place the time labels.
    auto startTick = timeAxis.removeFromLeft (48);
    auto endTick = timeAxis.removeFromRight (48);
    drawLabel (g, context, TextRole::axis, juce::String::fromUTF8 (u8"−6 s"), startTick,
               juce::Justification::centredLeft);
    drawLabel (g, context, TextRole::axis, "0 s", endTick, juce::Justification::centredRight);
    g.setColour (juce::Colour { 0xff554e46 });
    g.drawRect (main.toFloat());
    g.drawRect (delta.toFloat());
    g.drawHorizontalLine (delta.getCentreY(), float (delta.getX()), float (delta.getRight()));
    const auto pre = line (main, [] (const auto& p) { return p.pre_lufs_m; }, -72.0, 12.0, preColour, true);
    const auto post = line (main, [] (const auto& p) { return p.post_lufs_m; }, -72.0, 12.0, postColour, false);
    const auto difference = line (delta, [] (const auto& p) { return p.delta_lu; }, -24.0, 24.0, deltaColour, false);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    if (! pre && ! post)
        drawLabel (g, context, TextRole::status, "No values in the displayed range", main,
                   juce::Justification::centred);
    if (! difference)
        drawLabel (g, context, TextRole::status, "No values in the displayed range", delta,
                   juce::Justification::centred);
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

void paint (juce::Graphics& g, juce::Rectangle<int> body, bool sound, bool signal,
            const presentation::Context& context, const juce::String& caption,
            const KirinMeasureSoundView& soundView, const juce::String& soundMissing)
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
    drawLabel (g, context, TextRole::sectionTitle, name, area.removeFromTop (24).reduced (8, 0),
               juce::Justification::centredLeft);
    if (mode == Mode::automatic) paintEmptyAuto (g, area, context, caption);
    else if (mode == Mode::signal) paintEmptySignal (g, area, context);
    else paintSound (g, area, context, soundView, soundMissing);
}
}
