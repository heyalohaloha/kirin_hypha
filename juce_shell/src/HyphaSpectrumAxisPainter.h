#pragma once
#include "HyphaDisplayNumber.h"
#include "HyphaSpectrumGeometry.h"
#include "HyphaSpectrumMagnitudeChrome.h"
#include "HyphaSpectrumScope.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include <cmath>

namespace hypha::spectrum_axes
{
    inline juce::String axisFrequencyText (float hz)
    {
        if (hz < 1'000.0f)
            return juce::String (juce::roundToInt (hz));
        const float khz = hz / 1'000.0f;
        const float rounded = std::round (khz);
        return std::abs (khz - rounded) < 0.05f
                 ? juce::String (juce::roundToInt (rounded)) + "k"
                 : hypha::display_number::fixedAscii (khz, 1) + "k";
    }

    // LOW spends the whole width on 20-300 Hz, so its lines fall where bass decisions are made.
    inline void paintLowFrequencyAxis (juce::Graphics& g,
                                       juce::Rectangle<float> plot,
                                       float scale,
                                       float minimumHz,
                                       float maximumHz)
    {
        const auto scaledInt = [scale] (int value) {
            return juce::roundToInt ((float) value * scale);
        };
        const auto drawLabel = [&] (float hz, int x, juce::Justification justification)
        {
            text_style::drawText (g, axisFrequencyText (hz), x,
                                  juce::roundToInt (plot.getBottom()) + scaledInt (1),
                                  scaledInt (30), scaledInt (10), justification);
        };
        for (float hz : { 30.0f, 40.0f, 50.0f, 60.0f, 80.0f, 100.0f, 150.0f, 200.0f })
        {
            const bool named = hz == 50.0f || hz == 100.0f || hz == 200.0f;
            const float x = spectrum_geometry::xForFrequency (hz, minimumHz, maximumHz, plot);
            g.setColour (COL_MUTED.withAlpha (named ? 0.16f : 0.09f));
            g.drawLine (x, plot.getBottom() - 4.0f * scale, x, plot.getBottom(), 1.0f);
            if ((named && scale > 1.125f) || scale > 1.375f)
            {
                g.setColour (COL_TEXT_TERTIARY);
                drawLabel (hz, juce::roundToInt (x) - scaledInt (15),
                           juce::Justification::centred);
            }
        }
        g.setColour (COL_TEXT_TERTIARY);
        drawLabel (minimumHz, juce::roundToInt (plot.getX()), juce::Justification::centredLeft);
        text_style::drawText (g, axisFrequencyText (maximumHz) + " Hz",
                              juce::roundToInt (plot.getRight()) - scaledInt (46),
                              juce::roundToInt (plot.getBottom()) + scaledInt (1),
                              scaledInt (46), scaledInt (10), juce::Justification::centredRight);
    }

    inline void paintAxes (juce::Graphics& g,
                    juce::Rectangle<float> plot,
                    float scale,
                    float minimumHz,
                    float maximumHz,
                    bool absoluteObservation,
                    presentation::Context presentation, float range = 96.0f)
    {
        const auto scaled = [scale] (float value) { return value * scale; };
        const auto scaledInt = [scale] (int value) {
            return juce::roundToInt ((float) value * scale);
        };
        g.setFont (monoFont (presentation, typography::TextRole::axis,
                             typography::Composition::visualization));
        g.setColour (COL_TEXT_TERTIARY);
        if (absoluteObservation)
            spectrum_magnitude_chrome::paintAxis (g, plot, scale, true, true, presentation, range);
        else
        {
            const float zeroY = spectrum_geometry::yForDeltaDb (0.0f, plot);
            text_style::drawText (g, "+24", 0, juce::roundToInt (plot.getY()) - scaledInt (4),
                        scaledInt (21), scaledInt (10), juce::Justification::centredRight);
            text_style::drawText (g, "0", 0, juce::roundToInt (zeroY) - scaledInt (5),
                        scaledInt (21), scaledInt (10), juce::Justification::centredRight);
            text_style::drawText (g, "-24", 0, juce::roundToInt (plot.getBottom()) - scaledInt (6),
                        scaledInt (21), scaledInt (10), juce::Justification::centredRight);
            for (float db : { -12.0f, -6.0f, 6.0f, 12.0f })
            {
                const float y = spectrum_geometry::yForDeltaDb (db, plot);
                g.setColour (COL_MUTED.withAlpha (0.18f));
                g.drawLine (plot.getX(), y, plot.getX() + 4.0f * scale, y, 1.0f);
            }
        }
        if (maximumHz <= spectrum_scope::lowMaximumHz)
        {
            paintLowFrequencyAxis (g, plot, scale, minimumHz, maximumHz);
            return;
        }
        for (float hz : { 100.0f, 1'000.0f, 10'000.0f })
        {
            if (hz <= minimumHz || hz >= maximumHz)
                continue;
            const float x = spectrum_geometry::xForFrequency (
                hz, minimumHz, maximumHz, plot);
            g.setColour (COL_MUTED.withAlpha (0.13f));
            g.drawLine (x, plot.getBottom() - 4.0f * scale, x, plot.getBottom(), 1.0f);
        }
        if (scale > 1.375f)
        {
            g.setColour (COL_MUTED.withAlpha (0.20f));
            const float tickLength = scaled (3.0f);
            for (float hz : { 20.0f, 50.0f, 200.0f, 500.0f,
                              2'000.0f, 5'000.0f, 20'000.0f })
            {
                if (hz <= minimumHz || hz >= maximumHz)
                    continue;
                const float x = spectrum_geometry::xForFrequency (
                    hz, minimumHz, maximumHz, plot);
                g.drawLine (x, plot.getY(), x, plot.getY() + tickLength, 1.0f);
                g.drawLine (x, plot.getBottom() - tickLength, x, plot.getBottom(), 1.0f);
            }
        }

        g.setColour (COL_TEXT_TERTIARY);
        text_style::drawText (g, axisFrequencyText (minimumHz), juce::roundToInt (plot.getX()),
                    juce::roundToInt (plot.getBottom()) + scaledInt (1),
                    scaledInt (30), scaledInt (10), juce::Justification::centredLeft);
        if (minimumHz < 1'000.0f && maximumHz > 1'000.0f)
        {
            const float oneKhzX = spectrum_geometry::xForFrequency (
                1'000.0f, minimumHz, maximumHz, plot);
            text_style::drawText (g, "1k", juce::roundToInt (oneKhzX) - scaledInt (15),
                        juce::roundToInt (plot.getBottom()) + scaledInt (1),
                        scaledInt (30), scaledInt (10), juce::Justification::centred);
        }
        text_style::drawText (g, axisFrequencyText (maximumHz) + " Hz",
                    juce::roundToInt (plot.getRight()) - scaledInt (46),
                    juce::roundToInt (plot.getBottom()) + scaledInt (1),
                    scaledInt (46), scaledInt (10), juce::Justification::centredRight);
        if (scale > 1.125f)
        {
            g.setColour (COL_TEXT_TERTIARY);
            for (float hz : { 100.0f, 10'000.0f })
            {
                if (hz <= minimumHz || hz >= maximumHz)
                    continue;
                const float x = spectrum_geometry::xForFrequency (
                    hz, minimumHz, maximumHz, plot);
                // 右端の「22k Hz」に触れる目盛の字は出さない（線は残る）。
                const auto font = g.getCurrentFont();
                if (x + font.getStringWidthFloat (axisFrequencyText (hz)) * 0.5f + scaled (4.0f)
                        > plot.getRight() - font.getStringWidthFloat (axisFrequencyText (maximumHz) + " Hz"))
                    continue;
                text_style::drawText (g, axisFrequencyText (hz),
                            juce::roundToInt (x) - scaledInt (15),
                            juce::roundToInt (plot.getBottom()) + scaledInt (1),
                            scaledInt (30), scaledInt (10), juce::Justification::centred);
            }
        }
    }
}
