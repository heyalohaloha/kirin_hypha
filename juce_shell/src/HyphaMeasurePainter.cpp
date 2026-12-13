#include "HyphaMeasurePainter.h"
#include "HyphaTextStyle.h"
#include <algorithm>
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

juce::String pairedLegend (const char* slot, const std::uint8_t* label, std::uint32_t length)
{
    if (length == 0 || length > KIRIN_MEASURE_AB_LABEL_BYTES) return juce::String (slot);
    const auto name = juce::String::fromUTF8 (reinterpret_cast<const char*> (label), int (length)).trim();
    return name.isEmpty() ? juce::String (slot) : juce::String (slot) + "  " + name;
}

void drawPairedLegend (juce::Graphics& g, const presentation::Context& context,
                       const juce::String& text, juce::Rectangle<int> bounds, juce::Justification justification)
{
    g.setFont (labelFont (context, TextRole::legend, typography::Composition::visualization));
    text_style::drawEllipsizedKeepingVersion (g, text, bounds, justification, text_style::LabelPolicy::fixed);
}

void paintHarmonics (juce::Graphics& g, juce::Rectangle<int> panel,
                     const presentation::Context& context, const KirinMeasureHarmonicSeries& a,
                     const KirinMeasureHarmonicSeries* b, const KirinMeasureAbView* labels = nullptr)
{
    auto room = panel.reduced (5, 4);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    const auto rowHeight = static_cast<int> (std::ceil (labelFont (
        context, TextRole::readout, typography::Composition::visualization).getHeight()));
    const auto requiredRows = rowHeight * KIRIN_MEASURE_HARMONIC_ORDERS;
    if (room.getHeight() < 30 + requiredRows)
    {
        drawLabel (g, context, TextRole::status, "Enlarge the window to see HARMONICS",
                   room, juce::Justification::centred, 2);
        return;
    }
    drawLabel (g, context, TextRole::legend, b ? "HARMONICS  A / B" : "HARMONICS",
               room.removeFromTop (17), juce::Justification::centredLeft);
    drawLabel (g, context, TextRole::unit, "dBc", room.removeFromTop (13), juce::Justification::centredRight);
    if (b != nullptr && labels != nullptr && room.getHeight() >= 18 + requiredRows)
    {
        auto names = room.removeFromTop (18);
        names.removeFromLeft (21);
        auto left = names.removeFromLeft (names.getWidth() / 2);
        g.setColour (juce::Colour { 0xffe0bd7e });
        drawPairedLegend (g, context, pairedLegend ("A", labels->a_label, labels->a_label_len),
                   left.reduced (2, 0), juce::Justification::centredRight);
        g.setColour (juce::Colour { 0xff8a94a6 });
        drawPairedLegend (g, context, pairedLegend ("B", labels->b_label, labels->b_label_len),
                   names.reduced (2, 0), juce::Justification::centredRight);
    }
    const auto height = room.getHeight() / KIRIN_MEASURE_HARMONIC_ORDERS;
    const auto value = [] (const KirinMeasureHarmonicSeries& series, int index) {
        if ((series.measured_mask & (1u << index)) != 0 && std::isfinite (series.dbc[index]))
            return juce::String (series.dbc[index], 1);
        return juce::String::fromUTF8 (u8"—");
    };
    for (int index = 0; index < KIRIN_MEASURE_HARMONIC_ORDERS; ++index)
    {
        auto row = room.removeFromTop (height);
        g.setColour (juce::Colour { 0xffb9b3aa });
        drawLabel (g, context, TextRole::legend, "H" + juce::String (index + 2), row.removeFromLeft (21),
                   juce::Justification::centredLeft);
        if (b != nullptr)
        {
            g.setColour (juce::Colour { 0xff8a94a6 });
            drawLabel (g, context, TextRole::readout, value (*b, index), row.removeFromRight (row.getWidth() / 2),
                       juce::Justification::centredRight);
        }
        g.setColour (juce::Colour { 0xffe0bd7e });
        drawLabel (g, context, TextRole::readout, value (a, index), row, juce::Justification::centredRight);
    }
}
void paintEmptySignal (juce::Graphics& g, juce::Rectangle<int> panel,
                       const presentation::Context& context, bool showEmptyHarmonics, bool resultCanBeSaved)
{
    const auto* empty = resultCanBeSaved ? "RESULT NOT DISPLAYED" : "NO RESULT";
    auto room = panel.reduced (8, 4);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    if (room.getWidth() < 195 || room.getHeight() < 85)
    {
        drawLabel (g, context, TextRole::status, empty, room, juce::Justification::centred, 2);
        return;
    }
    if (showEmptyHarmonics)
    {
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
    }
    auto headers = room.removeFromTop (18).reduced (4, 0);
    auto difference = headers.removeFromRight (42);
    drawLabel (g, context, TextRole::legend, "RESPONSE", headers, juce::Justification::centredLeft);
    drawLabel (g, context, TextRole::axis, juce::String::fromUTF8 (u8"Δ dB"), difference,
               juce::Justification::centredRight);
    drawLabel (g, context, TextRole::axis, "Hz", room.removeFromBottom (14), juce::Justification::centred);
    const auto plot = room.reduced (4, 2);
    g.setColour (juce::Colour { 0xff554e46 });
    g.drawRect (plot.toFloat());
    g.setColour (juce::Colour { 0xffd6d0c6 });
    drawLabel (g, context, TextRole::status, empty, plot, juce::Justification::centred, 2);
}
const char* abReason (std::uint8_t status)
{
    switch (status)
    {
        case KIRIN_MEASURE_AB_MISSING_A: return "Pin a completed measurement to A";
        case KIRIN_MEASURE_AB_MISSING_B: return "Pin a completed measurement to B";
        case KIRIN_MEASURE_AB_DIFFERENT_PLAN: return "A and B used different test plans";
        case KIRIN_MEASURE_AB_NO_CURVE: return "Comparable RESPONSE curves unavailable";
        case KIRIN_MEASURE_AB_TOO_MANY_POINTS: return "RESPONSE curves exceed the display limit";
        default: return "Comparable RESPONSE curves unavailable";
    }
}
void paintResponse (juce::Graphics& g, juce::Rectangle<int> panel,
                    const presentation::Context& context, const KirinMeasureAbView& frame,
                    std::uint8_t status, bool compare)
{
    auto room = panel.reduced (8, 4);
    if (compare && status != KIRIN_MEASURE_AB_READY)
    {
        g.setColour (juce::Colour { 0xffd6d0c6 });
        drawLabel (g, context, TextRole::status, abReason (status), room,
                   juce::Justification::centred, 2);
        return;
    }
    const auto aCount = compare ? frame.a_count : frame.current_count;
    const auto bCount = compare ? frame.b_count : 0;
    if (aCount == 0 || aCount > KIRIN_MEASURE_AB_POINTS || bCount > KIRIN_MEASURE_AB_POINTS || (compare && bCount == 0))
        return;
    const auto* a = compare ? frame.a : frame.current;
    const auto* b = frame.b;
    auto legend = room.removeFromTop (19);
    auto xAxis = room.removeFromBottom (16);
    auto yAxis = room.removeFromLeft (45);
    const auto plot = room.reduced (1, 1).toFloat();
    g.setColour (juce::Colour { 0xffd6d0c6 });
    if (plot.getWidth() < 40 || plot.getHeight() < 28)
        return drawLabel (g, context, TextRole::status, "Enlarge the window to see RESPONSE", panel.reduced (8, 4), juce::Justification::centred, 2);
    auto minHz = a[0].hz, maxHz = a[0].hz, minDb = 0., maxDb = 0.;
    const auto range = [&] (const KirinMeasureAbPoint* p, std::uint32_t count)
    {
        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (! std::isfinite (p[i].hz) || ! std::isfinite (p[i].db) || p[i].hz <= 0.0)
                return false;
            minHz = std::min (minHz, p[i].hz); maxHz = std::max (maxHz, p[i].hz);
            minDb = std::min (minDb, p[i].db); maxDb = std::max (maxDb, p[i].db);
        }
        return true;
    };
    if (! range (a, aCount) || ! range (b, bCount)) return;
    minDb = std::floor (minDb / 6.) * 6. - 6.;
    maxDb = std::ceil (maxDb / 6.) * 6. + 6.;
    const auto dbSpan = maxDb - minDb;
    if (!std::isfinite (dbSpan) || dbSpan <= 0.0)
    {
        // Finite input values alone do not guarantee a representable axis.
        g.setColour (juce::Colour { 0xffd6d0c6 });
        drawLabel (g, context, TextRole::status, "Cannot display the response", room,
                   juce::Justification::centred, 2);
        return;
    }
    const auto logLow = std::log (minHz), logHigh = std::log (maxHz);
    const auto point = [&] (const KirinMeasureAbPoint& p) -> juce::Point<float>
    {
        const auto normalizedX = logHigh > logLow ? (std::log (p.hz) - logLow) / (logHigh - logLow) : 0.5;
        return { plot.getX() + float (normalizedX * plot.getWidth()),
                 plot.getY() + float ((maxDb - p.db) / dbSpan * plot.getHeight()) };
    };
    const auto gold = juce::Colour { 0xffe0bd7e };
    const auto blue = juce::Colour { 0xff8a94a6 };
    g.setColour (juce::Colour { 0xff554e46 });
    g.drawRect (plot);
    const auto zeroY = juce::roundToInt (point ({ minHz, 0., 0 }).y);
    g.drawHorizontalLine (zeroY, plot.getX(), plot.getRight());
    g.setColour (juce::Colour { 0xffb9b3aa });
    const auto levelName = [] (double db) { return juce::String (db, 0) + " dB"; };
    const auto frequencyName = [] (double hz) {
        return hz >= 1000.0 ? juce::String (hz / 1000.0, hz >= 10'000.0 ? 1 : 2) + " kHz"
                            : juce::String (hz, hz < 100.0 ? 1 : 0) + " Hz";
    };
    const auto upper = yAxis.removeFromTop (16), lower = yAxis.removeFromBottom (16);
    drawLabel (g, context, TextRole::axis, levelName (maxDb), upper, juce::Justification::centredRight);
    drawLabel (g, context, TextRole::axis, levelName (minDb), lower, juce::Justification::centredRight);
    if (zeroY >= yAxis.getY() + 8 && zeroY <= yAxis.getBottom() - 8)
        drawLabel (g, context, TextRole::axis, "0 dB", yAxis.withY (zeroY - 8).withHeight (16),
                   juce::Justification::centredRight);
    xAxis.removeFromLeft (45);
    if (maxHz > minHz && xAxis.getWidth() >= 124)
    {
        auto left = xAxis.removeFromLeft (xAxis.getWidth() / 2);
        drawLabel (g, context, TextRole::axis, frequencyName (minHz), left, juce::Justification::centredLeft);
        drawLabel (g, context, TextRole::axis, frequencyName (maxHz), xAxis, juce::Justification::centredRight);
    }
    else
        drawLabel (g, context, TextRole::axis, maxHz > minHz ? juce::String ("Hz") : frequencyName (minHz),
                   xAxis, juce::Justification::centred);
    {
        const juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (room);
        const auto curve = [&] (const KirinMeasureAbPoint* p, std::uint32_t count,
                                juce::Colour color, float weight)
        {
            g.setColour (color);
            for (std::uint32_t i = 0; i < count; ++i)
            {
                const auto here = point (p[i]);
                if (i > 0 && p[i].join_previous == 1)
                    g.drawLine (juce::Line<float> { point (p[i-1]), here }, weight);
                else
                {
                    const auto radius = juce::jmax (1.5f, weight * 0.7f);
                    g.fillEllipse (here.x - radius, here.y - radius, 2.0f * radius, 2.0f * radius);
                }
            }
        };
        // Keep both colours visible when two real responses coincide, without offsetting either measurement.
        if (compare) curve (b, bCount, blue, 3.4f);
        curve (a, aCount, gold, compare ? 1.6f : 2.0f);
    }
    g.setColour (gold);
    if (! compare)
    {
        drawLabel (g, context, TextRole::legend, "RESPONSE", legend, juce::Justification::centredLeft);
        return;
    }
    auto left = legend.removeFromLeft (legend.getWidth() / 2);
    drawPairedLegend (g, context, pairedLegend ("A", frame.a_label, frame.a_label_len),
               left.reduced (2, 0), juce::Justification::centredLeft);
    g.setColour (blue);
    drawPairedLegend (g, context, pairedLegend ("B", frame.b_label, frame.b_label_len),
               legend.reduced (2, 0), juce::Justification::centredLeft);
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
    double loudnessLow = -72.0, loudnessHigh = 12.0, deltaLimit = 24.0;
    for (std::uint32_t index = 0; index < view.count; ++index)
    {
        const auto& sample = view.points[index];
        if (!std::isfinite (sample.seconds_before_cutoff)
            || sample.seconds_before_cutoff < 0.0 || sample.seconds_before_cutoff > 6.0) continue;
        for (const auto level : { sample.pre_lufs_m, sample.post_lufs_m })
        {
            if (!std::isfinite (level) || std::abs (level) > 1000.0) continue;
            loudnessLow = std::min (loudnessLow, std::floor (level / 6.0) * 6.0);
            loudnessHigh = std::max (loudnessHigh, std::ceil (level / 6.0) * 6.0);
        }
        if (std::isfinite (sample.delta_lu) && std::abs (sample.delta_lu) <= 1000.0)
            deltaLimit = std::max (deltaLimit, std::ceil (std::abs (sample.delta_lu) / 6.0) * 6.0);
    }
    const auto line = [&] (juce::Rectangle<int> box, auto value, double lo, double hi,
                           juce::Colour colour, float thickness)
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
            if (! std::isfinite (t) || ! std::isfinite (y) || t < 0.0 || t > 6.0
                || std::abs (y) > 1000.0 || y < lo || y > hi)
            {
                present = false;
                continue;
            }
            const auto point = juce::Point<float> {
                box.getX() + float (1.0 - t / 6.0) * float (box.getWidth() - 1),
                box.getY() + float ((hi - y) / (hi - lo)) * float (box.getHeight() - 1)
            };
            if (present && previousTime > t && previousTime - t <= 0.17)
                g.drawLine (juce::Line<float> { previous, point }, thickness);
            else
            {
                const auto radius = 0.7f + thickness * 0.5f;
                g.fillEllipse (point.x - radius, point.y - radius, 2.0f * radius, 2.0f * radius);
            }
            present = drawn = true;
            previous = point;
            previousTime = t;
        }
        return drawn;
    };
    const auto preColour = juce::Colour { 0xff968c80 };
    const auto postColour = COL_SPECTRUM_POST;
    const auto deltaColour = COL_SPECTRUM_DELTA;
    const auto legend = [&] (juce::Rectangle<int> bounds, const juce::String& name,
                              juce::Colour colour, float thickness)
    {
        const auto sample = bounds.removeFromLeft (23).reduced (2, 0).toFloat();
        g.setColour (colour);
        const juce::Line<float> mark { { sample.getX(), sample.getCentreY() },
                                       { sample.getRight(), sample.getCentreY() } };
        g.drawLine (mark, thickness);
        g.setColour (juce::Colour { 0xffd6d0c6 });
        drawLabel (g, context, TextRole::legend, name, bounds, juce::Justification::centredLeft);
    };
    legend (loudnessLegend.removeFromLeft (55), "PRE", preColour, 1.25f);
    legend (loudnessLegend.removeFromLeft (61), "POST", postColour, 2.0f);
    const auto loudnessUnit = loudnessLegend.getWidth() >= 135
        ? juce::String (loudnessLow, 0) + " / " + juce::String (loudnessHigh, 0) + " LUFS-M"
        : juce::String ("LUFS-M");
    drawLabel (g, context, TextRole::unit, loudnessUnit, loudnessLegend, juce::Justification::centredRight);
    if (deltaLegend.getWidth() >= 250)
        drawLabel (g, context, TextRole::unit, juce::String::fromUTF8 (u8"±") + juce::String (deltaLimit, 0) + " LU",
                   deltaLegend.removeFromRight (74), juce::Justification::centredRight);
    legend (deltaLegend, juce::String::fromUTF8 (u8"POST − PRE · LU"), deltaColour, 1.3f);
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
    // Draw thick POST first and PRE on top, so an actual zero difference still shows both traces.
    const auto post = line (main, [] (const auto& p) { return p.post_lufs_m; }, loudnessLow, loudnessHigh, postColour, 2.0f);
    const auto pre = line (main, [] (const auto& p) { return p.pre_lufs_m; }, loudnessLow, loudnessHigh, preColour, 1.25f);
    const auto difference = line (delta, [] (const auto& p) { return p.delta_lu; }, -deltaLimit, deltaLimit, deltaColour, 1.3f);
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
    row = row.removeFromRight (modeControlWidth (row.getWidth()));
    const auto width = row.getWidth() / 3;
    for (auto* b : { &a, &s, &g })
    {
        b->setBounds (row.removeFromLeft (width).reduced (1, 0));
        b->setVisible (visible);
    }
}

void paint (juce::Graphics& g, juce::Rectangle<int> body, bool sound, bool signal,
            const presentation::Context& context, const juce::String& caption,
            const KirinMeasureSoundView& soundView, const juce::String& soundMissing,
            const KirinMeasureAbView* ab, std::uint8_t abStatus, bool compare, bool disclosureBlocked, bool resultCanBeSaved,
            const juce::String& soundTime, const MeasurePresentation* session)
{
    auto area = body.reduced (8);
    auto actions = area.removeFromTop (32).removeFromTop (26);
    actions.removeFromRight (modeControlWidth (actions.getWidth()));
    if (! disclosureBlocked && sound && soundView.count != 0)
    {
        g.setColour (juce::Colour { 0xffe0bd7e });
        if (resultCanBeSaved)
        {
            actions.removeFromLeft (110);
            if (actions.getWidth() >= 125)
                drawLabel (g, context, TextRole::status, "400 ms   " + soundTime,
                           actions, juce::Justification::centredLeft);
        }
        else if (! actions.isEmpty()) // a narrow window still says why there is no Save result (Astra 12-13 C-1)
            drawLabel (g, context, TextRole::status, "Cannot save this reading",
                       actions, juce::Justification::centredLeft, 2);
    }
    if (area.isEmpty()) return;
    g.setColour (juce::Colour { 0xff201e1b });
    g.fillRoundedRectangle (area.toFloat(), 5.0f);
    g.setColour (juce::Colour { 0xff756c5c });
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 5.0f, 1.0f);
    const auto mode = selectedMode (sound, signal);
    static const MeasurePresentation empty;
    const auto& view = session != nullptr ? *session : empty;
    if (! disclosureBlocked && mode == Mode::automatic)
    {
        actions.removeFromLeft (228);
        if (view.disabledReason.isNotEmpty() && ! view.active())
            drawLabel (g, context, TextRole::status, i18n::tr (view.disabledReason),
                       actions, juce::Justification::centredLeft, 2);
        return paintAuto (g, context, view, MeasureLayout (area).inventory (view.automatic.rows.size()));
    }
    if (! disclosureBlocked && mode == Mode::signal && ! compare
        && paintSeries (g, context, view.signal, MeasureLayout (area))) return;
    if (! disclosureBlocked && mode == Mode::signal && ! compare
        && ((view.signal.viewingPlan && view.signal.selection.usable())
            || (ab == nullptr || (ab->current_count == 0 && ab->current_harmonics.measured_mask == 0))))
        return paintSignal (g, context, view.signal, MeasureLayout (area),
                            // Before the first path observation a supplied status is the only evidence.
                            view.pathState.isEmpty() && caption.isNotEmpty()
                                ? i18n::tr (caption.upToFirstOccurrenceOf (". Use SOUND", false, false))
                                : view.disabledReason.isNotEmpty() ? i18n::tr (view.disabledReason) : caption);
    const auto* name = mode == Mode::sound ? "SOUND" : "SIGNAL";
    g.setColour (juce::Colour { 0xffeee5d6 });
    auto heading = area.removeFromTop (24).reduced (8, 0);
    // At the smallest sizes the selected tab already names the mode.
    const auto font = labelFont (context, TextRole::status, typography::Composition::visualization);
    auto readout = caption;
    if (! signal && text_style::shownWidth (font, readout) > heading.getWidth())
        readout = readout.replace ("   ", " ").replace ("  ", " ");
    if (disclosureBlocked || compare || readout.isEmpty()
        || text_style::shownWidth (font, readout) + 85.0f <= heading.getWidth())
        drawLabel (g, context, TextRole::sectionTitle, name, heading.removeFromLeft (70),
                   juce::Justification::centredLeft);
    if (! disclosureBlocked && ! compare && readout.isNotEmpty())
    {
        const bool wrap = ! signal && text_style::shownWidth (font, readout) > heading.getWidth();
        if (wrap)
        {
            const auto height = int (std::ceil (text_style::shownWrappedHeight (readout, font, heading.getWidth())));
            heading.setBottom (area.removeFromTop (juce::jmax (0, height - heading.getHeight())).getBottom());
        }
        drawLabel (g, context, TextRole::status, readout, heading, juce::Justification::centredRight, wrap ? 2 : 1);
    }
    if (disclosureBlocked)
    {
        drawLabel (g, context, TextRole::status, "Available after Blind Compare",
                   area, juce::Justification::centred, 2);
        return;
    }
    if (mode == Mode::signal)
    {
        const auto* current = ab != nullptr ? &ab->current_harmonics : nullptr;
        const auto* a = compare && ab != nullptr ? &ab->a_harmonics : current;
        const auto* b = compare && ab != nullptr ? &ab->b_harmonics : nullptr;
        const bool haveResponse = ab != nullptr
            && (compare ? abStatus == KIRIN_MEASURE_AB_READY : ab->current_count != 0);
        const bool haveHarmonics = a != nullptr && a->measured_mask != 0
            && (b == nullptr || b->measured_mask != 0);
        if (haveHarmonics && !haveResponse)
        {
            paintHarmonics (g, area, context, *a, b, area.getWidth() >= 195 ? ab : nullptr);
            return;
        }
        if (haveHarmonics && area.getWidth() >= 335)
            paintHarmonics (g, area.removeFromRight (b == nullptr ? 93 : 135), context, *a, b);
        if (ab != nullptr && (compare || ab->current_count != 0))
            paintResponse (g, area, context, *ab, abStatus, compare);
        else
            paintEmptySignal (g, area, context, !haveHarmonics, resultCanBeSaved);
    }
    else if (mode == Mode::sound) paintSound (g, area, context, soundView,
                     soundMissing.isEmpty() ? juce::String ("Waiting for POST. Check playback") : soundMissing);
}
}
// Keep one translation unit across all four existing renderer targets.
#include "measure/AutoTerrainPainter.cpp"
#include "measure/AutoInventoryPainter.cpp"
#include "measure/SignalPlanPainter.cpp"
#include "measure/SignalResultPainter.cpp"
