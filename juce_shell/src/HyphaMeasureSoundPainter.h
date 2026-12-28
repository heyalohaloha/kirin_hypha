#pragma once

// Included only by HyphaMeasurePainter.cpp.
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
    // An accepted stopped view keeps its exact plot and existing completion text.
    // If the status and plot cannot both fit, keep the original status rather than clipping.
    if (missing.startsWith ("Measurement complete at "))
    {
        if (room.getWidth() < 180 || room.getHeight() < 125)
        {
            drawLabel (g, context, TextRole::status, missing, room, juce::Justification::centred, 2);
            return;
        }
        drawLabel (g, context, TextRole::status, missing, room.removeFromTop (40),
                   juce::Justification::centred, 2);
    }
    if (room.getWidth() < 180 || room.getHeight() < 85)
    {
        drawLabel (g, context, TextRole::status, "Enlarge the window to see the SOUND plot",
                   room, juce::Justification::centred, 2);
        return;
    }
    // 主の値は差 1 つ。高さがある面では大きく出す（900 の面と同じ水色）。
    if (const auto newest = sound_hero::figure (view).last; newest && room.getHeight() >= 150)
    {
        auto row = room.removeFromTop (juce::jlimit (28, 40, room.getHeight() / 6));
        const auto value = (sound_hero::same (newest->delta) ? juce::String()
                               : juce::String::fromUTF8 (newest->delta > 0. ? "+" : u8"−")) + sound_hero::amount (newest->delta) + " LU";
        const auto face = labelFont (labelFont (context, TextRole::readout, typography::Composition::visualization),
                                     float (row.getHeight()) - 6.0f);
        const auto width = juce::jmin (row.getWidth() / 2, int (std::ceil (text_style::shownWidth (face, value))) + 10);
        g.setColour (COL_SPECTRUM_DELTA);
        g.setFont (labelFont (face, face.getHeight()));
        text_style::drawText (g, value, row.removeFromLeft (width), juce::Justification::centredLeft, false);
        drawLabel (g, context, TextRole::status,
                   sound_hero::headline (newest->delta, newest->ago, missing.startsWith ("Measurement complete at ")),
                   row, juce::Justification::centredLeft);
    }
    constexpr int legendHeight = 16;
    constexpr int timeAxisHeight = 15;
    const auto trendHeight = room.getHeight() - 2 * legendHeight - timeAxisHeight;
    auto loudnessLegend = room.removeFromTop (legendHeight);
    auto main = room.removeFromTop (trendHeight * 2 / 3);
    auto deltaLegend = room.removeFromTop (legendHeight);
    auto timeAxis = room.removeFromBottom (timeAxisHeight);
    auto delta = room;
    // LUFS の目盛は一番大きい値の少し上から 48 dB 分。固定の -72〜12 では線が平らに見える。
    double loudest = -std::numeric_limits<double>::infinity(), deltaLimit = 24.0;
    for (std::uint32_t index = 0; index < view.count; ++index)
    {
        const auto& sample = view.points[index];
        if (!std::isfinite (sample.seconds_before_cutoff)
            || sample.seconds_before_cutoff < 0.0 || sample.seconds_before_cutoff > 6.0) continue;
        for (const auto level : { sample.pre_lufs_m, sample.post_lufs_m })
        {
            if (!std::isfinite (level) || std::abs (level) > 1000.0) continue;
            loudest = std::max (loudest, level);
        }
        if (std::isfinite (sample.delta_lu) && std::abs (sample.delta_lu) <= 1000.0)
            deltaLimit = std::max (deltaLimit, std::ceil (std::abs (sample.delta_lu) / 6.0) * 6.0);
    }
    const auto loudnessHigh = std::isfinite (loudest) ? std::ceil ((loudest + 3.0) / 6.0) * 6.0 : 0.0;
    const auto loudnessLow = loudnessHigh - 48.0;
    const auto line = [&] (juce::Rectangle<int> box, auto value, double lo, double hi,
                           juce::Colour colour, float thickness)
    {
        const juce::Graphics::ScopedSaveState scopedState (g);
        if (! g.reduceClipRegion (box)) return false;
        g.setColour (colour);
        curve_runs::Trace trace;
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
            if (! (present && previousTime > t && previousTime - t <= 0.17))
            {
                trace.gap();
                const auto radius = 0.7f + thickness * 0.5f;
                g.fillEllipse (point.x - radius, point.y - radius, 2.0f * radius, 2.0f * radius);
            }
            trace.add (point);
            present = drawn = true;
            previousTime = t;
        }
        g.strokePath (trace.path(), juce::PathStrokeType (thickness));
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
        ? hypha::display_number::fixed (loudnessLow, 0) + " / " + hypha::display_number::fixed (loudnessHigh, 0) + " LUFS-M"
        : juce::String ("LUFS-M");
    drawLabel (g, context, TextRole::unit, loudnessUnit, loudnessLegend, juce::Justification::centredRight);
    if (deltaLegend.getWidth() >= 250)
        drawLabel (g, context, TextRole::unit, juce::String::fromUTF8 (u8"±") + hypha::display_number::fixedAscii (deltaLimit, 0) + " LU",
                   deltaLegend.removeFromRight (74), juce::Justification::centredRight);
    auto zeroLegend = deltaLegend.getWidth() >= 210 ? deltaLegend.removeFromRight (63)
                                                  : juce::Rectangle<int> {};
    legend (deltaLegend, juce::String::fromUTF8 (u8"POST − PRE · LU"), deltaColour, 1.3f);
    // Use the graph ends, not padded text, to place the time labels.
    auto startTick = timeAxis.removeFromLeft (48);
    auto endTick = timeAxis.removeFromRight (48);
    drawLabel (g, context, TextRole::axis, juce::String::fromUTF8 (u8"−6 s"), startTick,
               juce::Justification::centredLeft);
    drawLabel (g, context, TextRole::axis, "0 s", endTick, juce::Justification::centredRight);
    g.setColour (juce::Colour { 0xff6f6860 });
    g.drawRect (main.toFloat());
    g.drawRect (delta.toFloat());
    g.drawHorizontalLine (delta.getCentreY(), float (delta.getX()), float (delta.getRight()));
    // Draw thick POST first and PRE on top, so an actual zero difference still shows both traces.
    const auto post = line (main, [] (const auto& p) { return p.post_lufs_m; }, loudnessLow, loudnessHigh, postColour, 2.0f);
    const auto pre = line (main, [] (const auto& p) { return p.pre_lufs_m; }, loudnessLow, loudnessHigh, preColour, 1.25f);
    const auto difference = line (delta, [] (const auto& p) { return p.delta_lu; }, -deltaLimit, deltaLimit, deltaColour, 1.3f);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    // Axis reference, not a metric or a warning. A missing aligned sample never gets
    // a 0 LU caption. Both polarities keep the same Delta trace colour and slope.
    if (difference && ! zeroLegend.isEmpty())
        drawLabel (g, context, TextRole::unit, "0 LU", zeroLegend, juce::Justification::centredRight);
    if (! pre && ! post)
        drawLabel (g, context, TextRole::status, "No values in the displayed range", main,
                   juce::Justification::centred);
    if (! difference)
        drawLabel (g, context, TextRole::status, "No values in the displayed range", delta,
                   juce::Justification::centred);
}
