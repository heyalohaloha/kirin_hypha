#include "HyphaPerceptualPainter.h"
#include "HyphaStoppedHistory.h"
#include "HyphaHostAvailability.h"

#include "HyphaSpectrumGeometry.h"
#include "HyphaAnalysisUiText.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hypha::perceptual_painter
{
namespace
{
    constexpr double displayRangeAcum = 2.0;

    juce::String channelModeText (uint8_t mode)
    {
        if (mode == KIRIN_SPECTRUM_CHANNEL_MID) return "MID";
        if (mode == KIRIN_SPECTRUM_CHANNEL_SIDE) return "SIDE";
        return "LR";
    }

    juce::String statusText (uint8_t status, const juce::String& analysisOwnerNames,
                             live_compare::LoopPairingBlock pairingLoopBlock)
    {
        if (host_availability::outputLatencyUnavailable (status)) return host_availability::outputLatencyText();
        if (status == KIRIN_SPECTRUM_NO_PAIR)
            return "PAIR PRE TO VIEW DIFFERENCE\nPOST SHARPNESS IS IN LIVE";
        if (*pairing_loop_text::analysisStatus (status, pairingLoopBlock) != 0)
            return pairing_loop_text::analysisStatus (status, pairingLoopBlock);
        if (status == KIRIN_SPECTRUM_WARMING_UP) return "PREPARING ANALYSIS";
        if (status == KIRIN_SPECTRUM_UNAVAILABLE) return "ANALYSIS DATA UNAVAILABLE";
        if (status == KIRIN_SPECTRUM_IN_USE)
            return analysis_ui::slotsInUseStatus (analysisOwnerNames);
        return {};
    }

    juce::Rectangle<float> historyPlot (juce::Rectangle<float> outer, float scale)
    {
        outer.removeFromTop ((scale > 1.1f ? 27.0f : 17.0f) * scale);
        outer.removeFromBottom (10.0f * scale);
        return outer;
    }

    float yForValue (double value, juce::Rectangle<float> plot)
    {
        const auto clipped = juce::jlimit (-displayRangeAcum, displayRangeAcum, value);
        return juce::jmap (static_cast<float> (clipped),
                           static_cast<float> (displayRangeAcum),
                           static_cast<float> (-displayRangeAcum),
                           plot.getY(), plot.getBottom());
    }

    void paintMode (juce::Graphics& g,
                    juce::Rectangle<float> outer,
                    float scale,
                    const PaintState& state)
    {
        if (spectrum_geometry::viewOnly (scale))
            return; // 100% is view-only: the header names a non-LR mode instead.
        g.setFont (monoFont (state.presentation, typography::TextRole::navigation,
                             typography::Composition::visualization));
        if (state.actionNotice.isNotEmpty())
        {
            g.setColour (COL_MUTED.withAlpha (0.90f));
            text_style::drawText (g, state.actionNotice,
                        outer.removeFromTop (13.0f * scale),
                        juce::Justification::centredLeft);
            return;
        }
        for (size_t index = 0; index < ui_contract::spectrumChannelModeWidths.size(); ++index)
        {
            const auto mode = static_cast<uint8_t> (index);
            const auto segment = spectrum_geometry::channelModeBoundsFor (index, outer, scale);
            const bool selected = mode == state.channelMode;
            const bool unavailable = mode == KIRIN_SPECTRUM_CHANNEL_SIDE
                                  && state.inputChannels == 1u;
            if (selected)
                surface_material::paintControl (
                    g, segment, false, false, true, COL_SPECTRUM_DELTA_BR,
                    3.0f * scale);
            g.setColour (unavailable ? COL_MUTED.withAlpha (0.30f)
                                     : selected ? COL_SPECTRUM_DELTA_BR.withAlpha (0.98f)
                                                : COL_TEXT_SECONDARY);
            text_style::drawText (g, channelModeText (mode), segment.toNearestInt(),
                        juce::Justification::centred);
        }
    }

    void paintHeader (juce::Graphics& g,
                      juce::Rectangle<float> outer,
                      float scale,
                      const PaintState& state)
    {
        const bool viewOnly = spectrum_geometry::viewOnly (scale);
        const float left = outer.getX() + (viewOnly ? 0.0f : 84.0f * scale);
        const float right = outer.getRight();
        g.setFont (monoFont (state.presentation, typography::TextRole::readout,
                             typography::Composition::visualization));
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.96f));
        const auto mode = viewOnly && state.channelMode != KIRIN_SPECTRUM_CHANNEL_LR
            ? "  " + channelModeText (state.channelMode) : juce::String();
        text_style::drawText (g, juce::String (juce::CharPointer_UTF8 ("Δ SHARPNESS")) + mode,
                    juce::Rectangle<float> (left, outer.getY(), (viewOnly ? 130.0f : 76.0f) * scale,
                                            13.0f * scale),
                    juce::Justification::centredLeft);
        if (! state.snapshotValid)
            return;

        const auto signedValue = juce::String (state.snapshot.delta_sharpness >= 0.0 ? "+" : "")
                               + juce::String (state.snapshot.delta_sharpness, 2);
        const float readoutWidth = 67.0f * scale;
        g.setColour (COL_SPECTRUM_DELTA_BR.withAlpha (0.98f));
        text_style::drawText (g, signedValue + " acum",
                    juce::Rectangle<float> (right - readoutWidth, outer.getY(),
                                            readoutWidth, 13.0f * scale),
                    juce::Justification::centredRight);

        if (scale > 1.1f)
        {
            g.setFont (monoFont (state.presentation, typography::TextRole::legend,
                                 typography::Composition::visualization));
            g.setColour (COL_SPECTRUM_PRE.withAlpha (0.88f));
            const auto text = "PRE " + juce::String (state.snapshot.pre_sharpness, 2)
                            + "   POST " + juce::String (state.snapshot.post_sharpness, 2);
            text_style::drawText (g, text,
                        juce::Rectangle<float> (left, outer.getY() + 12.0f * scale,
                                                right - left, 11.0f * scale),
                        juce::Justification::centredLeft);
        }
    }

    void paintAxes (juce::Graphics& g, juce::Rectangle<float> plot, float scale,
                    presentation::Context presentation)
    {
        const float zeroY = yForValue (0.0, plot);
        g.setFont (monoFont (presentation, typography::TextRole::axis,
                             typography::Composition::visualization));
        g.setColour (COL_MUTED.withAlpha (0.86f));
        const int labelWidth = juce::roundToInt (21.0f * scale);
        const int labelHeight = juce::roundToInt (10.0f * scale);
        text_style::drawText (g, "+2", 0, juce::roundToInt (plot.getY()) - 4,
                    labelWidth, labelHeight, juce::Justification::centredRight);
        text_style::drawText (g, "0", 0, juce::roundToInt (zeroY) - labelHeight / 2,
                    labelWidth, labelHeight, juce::Justification::centredRight);
        text_style::drawText (g, "-2", 0, juce::roundToInt (plot.getBottom()) - labelHeight + 3,
                    labelWidth, labelHeight, juce::Justification::centredRight);

        for (double value : { -1.0, 1.0 })
        {
            g.setColour (COL_MUTED.withAlpha (0.16f));
            const float y = yForValue (value, plot);
            g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
        }
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.48f));
        g.drawHorizontalLine (juce::roundToInt (zeroY), plot.getX(), plot.getRight());
        for (double seconds : { 3.0, 6.0 })
        {
            const float x = plot.getRight() - static_cast<float> (
                seconds / perceptual_history::historySeconds) * plot.getWidth();
            g.setColour (COL_MUTED.withAlpha (0.12f));
            g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
        }
        g.setColour (COL_MUTED.withAlpha (0.86f));
        text_style::drawText (g, "-6s", juce::roundToInt (plot.getX()),
                    juce::roundToInt (plot.getBottom()), 28, labelHeight,
                    juce::Justification::centredLeft);
        text_style::drawText (g, "-3", juce::roundToInt (plot.getCentreX()) - 14,
                    juce::roundToInt (plot.getBottom()), 28, labelHeight,
                    juce::Justification::centred);
        text_style::drawText (g, "NOW", juce::roundToInt (plot.getRight()) - 30,
                    juce::roundToInt (plot.getBottom()), 30, labelHeight,
                    juce::Justification::centredRight);
    }

    struct PlotPoints
    {
        std::array<juce::Point<float>, perceptual_history::historyCapacity> values {};
        size_t count = 0u;
    };

    PlotPoints pointsFor (
        const perceptual_history::History& history,
        juce::Rectangle<float> plot)
    {
        PlotPoints points;
        points.count = history.size();
        for (size_t index = 0; index < history.size(); ++index)
        {
            const float age = static_cast<float> (history.ageSecondsAt (index));
            const float x = plot.getRight()
                          - age / static_cast<float> (perceptual_history::historySeconds)
                                * plot.getWidth();
            points.values[index] = { x, yForValue (history.sampleAt (index).delta, plot) };
        }
        return points;
    }

    juce::Path smoothPath (const PlotPoints& points, size_t first, size_t end)
    {
        juce::Path path;
        if (first >= end || end > points.count)
            return path;
        path.startNewSubPath (points.values[first]);
        for (size_t index = first + 1u; index < end; ++index)
        {
            const auto previous = points.values[index - 1u];
            const auto current = points.values[index];
            const auto midpoint = (previous + current) * 0.5f;
            path.quadraticTo (previous, midpoint);
        }
        if (end - first > 1u)
            path.lineTo (points.values[end - 1u]);
        return path;
    }

    void paintRun (juce::Graphics& g,
                   const PlotPoints& points,
                   size_t first,
                   size_t end,
                   juce::Rectangle<float> plot,
                   float zeroY,
                   float scale)
    {
        auto curve = smoothPath (points, first, end);
        if (end - first > 1u)
        {
            auto fill = curve;
            fill.lineTo (points.values[end - 1u].x, zeroY);
            fill.lineTo (points.values[first].x, zeroY);
            fill.closeSubPath();

            // Fill density is a fact about distance from zero, never about the age or value of
            // the first history point. Anchoring this gradient to points[first] made the whole
            // fill fade or collapse as that point moved out of the six-second window. Clip two
            // fixed plot-space gradients to the factual curve instead: quiet at zero, denser
            // toward either display edge, and identical at every point in time.
            const auto distanceGradient = [] (float edgeY, float zeroLineY)
            {
                juce::ColourGradient gradient (
                    COL_SPECTRUM_DELTA.withAlpha (0.68f), 0.0f, edgeY,
                    COL_SPECTRUM_DELTA.withAlpha (0.07f), 0.0f, zeroLineY, false);
                gradient.addColour (0.25, COL_SPECTRUM_DELTA.withAlpha (0.54f));
                gradient.addColour (0.50, COL_SPECTRUM_DELTA.withAlpha (0.38f));
                gradient.addColour (0.75, COL_SPECTRUM_DELTA.withAlpha (0.22f));
                return gradient;
            };

            juce::Graphics::ScopedSaveState clippedFill (g);
            g.reduceClipRegion (fill);

            auto positiveGradient = distanceGradient (plot.getY(), zeroY);
            g.setGradientFill (positiveGradient);
            g.fillRect (juce::Rectangle<float> (
                plot.getX(), plot.getY(), plot.getWidth(), zeroY - plot.getY()));

            auto negativeGradient = distanceGradient (plot.getBottom(), zeroY);
            g.setGradientFill (negativeGradient);
            g.fillRect (juce::Rectangle<float> (
                plot.getX(), zeroY, plot.getWidth(), plot.getBottom() - zeroY));
        }
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.16f));
        g.strokePath (curve, juce::PathStrokeType (4.2f * scale,
                      juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.90f));
        g.strokePath (curve, juce::PathStrokeType (1.45f * scale,
                      juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void paintHistory (juce::Graphics& g,
                       juce::Rectangle<float> plot,
                       float scale,
                       const perceptual_history::History& history)
    {
        const auto points = pointsFor (history, plot);
        if (points.count == 0u)
            return;
        const float zeroY = yForValue (0.0, plot);
        size_t runStart = 0u;
        for (size_t index = 1u; index <= points.count; ++index)
        {
            if (index == points.count || ! history.sampleAt (index).continuesPrevious)
            {
                if (index - runStart > 1u)
                    paintRun (g, points, runStart, index, plot, zeroY, scale);
                else if (index < points.count)
                {
                    // A one-point run has a measured observation but no line to stroke.
                    // Keep its dot without joining across the gap or duplicating the newest marker.
                    const auto point = points.values[runStart];
                    const auto radius = 0.9f * scale;
                    g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.90f));
                    g.fillEllipse (point.x - radius, point.y - radius,
                                   2.0f * radius, 2.0f * radius);
                }
                runStart = index;
            }
        }

        // Sharpness is a six-second history, so its ink must not age or acquire a moving
        // high-emphasis tail. The curve and fill above remain uniform across the factual run;
        // only this point identifies the newest exact observation.
        const auto newest = points.values[points.count - 1u];
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.20f));
        g.fillEllipse (newest.x - 4.0f * scale, newest.y - 4.0f * scale,
                       8.0f * scale, 8.0f * scale);
        g.setColour (COL_SPECTRUM_DELTA_BR.withAlpha (0.98f));
        g.fillEllipse (newest.x - 1.8f * scale, newest.y - 1.8f * scale,
                       3.6f * scale, 3.6f * scale);
    }
}

void paint (juce::Graphics& g,
            juce::Rectangle<float> bounds,
            const PaintState& state)
{
    const float scale = spectrum_geometry::visualScaleFor (bounds);
    const auto outer = spectrum_geometry::plotBoundsFor (bounds);
    const auto plot = historyPlot (outer, scale);
    paintMode (g, outer, scale, state);
    paintHeader (g, outer, scale, state);
    surface_material::paintObservationWell (g, plot);
    paintAxes (g, plot, scale, state.presentation);

    if (! state.snapshotValid || state.history.empty())
    {
        // Stopped: the six seconds already measured stay, dimmed, under the status.
        if ((! state.signalActive || state.waitingForFresh) && ! state.history.empty())
            stopped_history::paintDimmed (g, [&] { paintHistory (g, plot, scale, state.history); });
        const auto text = ! state.signalActive ? juce::String ("INACTIVE")
            : state.waitingForFresh && state.snapshot.status == KIRIN_SPECTRUM_ACTIVE
                ? juce::String ("PREPARING ANALYSIS")
            : ! state.haveSnapshot && state.pairingLoopBlock == live_compare::LoopPairingBlock::auCycle
                ? juce::String (pairing_loop_text::status (state.pairingLoopBlock)) : state.haveSnapshot
                            ? statusText (state.snapshot.status, state.analysisOwnerNames, state.pairingLoopBlock)
                                             : juce::String ("PREPARING ANALYSIS");
        if (text.isNotEmpty())
        {
            g.setColour (COL_MUTED);
            g.setFont (monoFont (state.presentation, typography::TextRole::status,
                                 typography::Composition::visualization));
            text_style::draw (g, text, plot.toNearestInt(), state.presentation,
                              typography::TextRole::status, juce::Justification::centred,
                              2, typography::Composition::visualization);
        }
        return;
    }
    paintHistory (g, plot, scale, state.history);
}
}
