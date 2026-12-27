#include "HyphaAbsolutePainter.h"
#include "HyphaCurveRuns.h"
#include "HyphaDisplayNumber.h"
#include "HyphaDisplayDecimal.h"
#include "HyphaStoppedHistory.h"
#include "HyphaHostAvailability.h"

#include "HyphaSpectrumGeometry.h"
#include "HyphaAnalysisUiText.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#include <array>
#include <cmath>
#include <limits>

namespace hypha::absolute_painter
{
double displayValueOrFloor (double measuredValue, double displayMinimum) noexcept
{
    return std::isfinite (measuredValue) ? measuredValue : displayMinimum;
}

juce::String factValueText (double measuredValue, int decimals)
{
    // Keep the unavailable token ASCII-only. A raw em dash passed to juce::String's narrow-char
    // constructor follows the Windows system code page and becomes mojibake in Studio One.
    return std::isfinite (measuredValue) ? hypha::display_number::fixedAscii (display_decimal::rounded (measuredValue, decimals), decimals)
                                         : "--";
}

namespace
{
    constexpr double historySeconds = 6.0;
    constexpr double lufsMinimum = -42.0;
    constexpr double lufsMaximum = 0.0;
    constexpr double peakMinimum = -30.0;
    constexpr double peakMaximum = 6.0;
    constexpr double sharpnessMinimum = 0.0;
    constexpr double sharpnessMaximum = 3.0;

    juce::String statusText (uint8_t status, const juce::String& analysisOwnerNames)
    {
        if (host_availability::outputLatencyUnavailable (status)) return host_availability::outputLatencyText();
        if (status == KIRIN_SPECTRUM_WARMING_UP) return "PREPARING ANALYSIS";
        if (status == KIRIN_SPECTRUM_IN_USE)
            return analysis_ui::slotsInUseStatus (analysisOwnerNames);
        if (status == KIRIN_SPECTRUM_UNAVAILABLE) return "ANALYSIS DATA UNAVAILABLE";
        return {};
    }

    float yFor (double value, double minimum, double maximum,
                juce::Rectangle<float> plot)
    {
        const auto clipped = juce::jlimit (minimum, maximum, value);
        return juce::jmap (static_cast<float> (clipped),
                           static_cast<float> (maximum),
                           static_cast<float> (minimum), plot.getY(), plot.getBottom());
    }

    juce::Rectangle<float> valueBand (juce::Rectangle<float> plot,
                                      float topProportion,
                                      float bottomProportion)
    {
        const float top = plot.getY() + topProportion * plot.getHeight();
        const float bottom = plot.getY() + bottomProportion * plot.getHeight();
        return { plot.getX(), top, plot.getWidth(), bottom - top };
    }

    juce::Rectangle<float> absoluteOuterPlot (juce::Rectangle<float> bounds, float scale)
    {
        return bounds
            .withTrimmedLeft ((float) ui_contract::spectrumPlotLeftInset * scale)
            .withTrimmedRight ((float) ui_contract::spectrumPlotRightInset * scale)
            .withTrimmedTop (ui_contract::absolutePlotTopInset * scale)
            .withTrimmedBottom (ui_contract::absolutePlotBottomInset * scale);
    }

    juce::String factText (const char* compact, const char* full,
                           double value, int decimals, float scale, bool held)
    {
        const auto label = scale > 1.1f ? full : compact;
        return juce::String (label) + " " + (held ? juce::String ("---") : factValueText (value, decimals));
    }

    void paintHeader (juce::Graphics& g, juce::Rectangle<float> area,
                      float scale, const PaintState& state)
    {
        if (state.sharpnessOnly)
        {
            const auto value = state.haveNumericSnapshot
                ? state.numericSnapshot.sharpness
                : std::numeric_limits<double>::quiet_NaN();
            const auto label = scale > 1.1f ? "POST SHARPNESS " : "POST SH ";
            g.setFont (monoFont (state.presentation, typography::TextRole::readout,
                                 typography::Composition::visualization));
            g.setColour (COL_SPECTRUM_POST.withAlpha (0.98f));
            text_style::drawText (g, juce::String (label) + (state.warmingHeld ? juce::String ("---") : factValueText (value, 2)) + " acum",
                        area, juce::Justification::centred);
            return;
        }
        const auto third = area.getWidth() / 3.0f;
        g.setFont (monoFont (state.presentation, typography::TextRole::readout,
                             typography::Composition::visualization));
        auto latest = state.numericSnapshot;
        if (! state.haveNumericSnapshot)
            latest.lufs_m = latest.true_peak = latest.sharpness = std::numeric_limits<double>::quiet_NaN();
        // One meaning, one colour on every page: the POST level in gold, true peak in the cyan
        // of the VU peak bars, Sharpness in its lilac.
        const std::array<juce::Colour, 3> colours {
            COL_SPECTRUM_POST, COL_SPECTRUM_DELTA, COL_SHARPNESS
        };
        const std::array<juce::String, 3> text {
            factText ("M", "LUFS-M", latest.lufs_m, 1, scale, state.warmingHeld),
            factText ("TP", "TRUE PEAK", latest.true_peak, 1, scale, state.warmingHeld),
            factText ("SH", "SHARPNESS", latest.sharpness, 2, scale, state.warmingHeld)
        };
        for (size_t index = 0u; index < text.size(); ++index)
        {
            g.setColour (colours[index].withAlpha (0.98f));
            text_style::drawText (g, text[index],
                        juce::Rectangle<float> (area.getX() + third * static_cast<float> (index),
                                                area.getY(), third, area.getHeight()),
                        juce::Justification::centred);
        }
    }

    void paintAxes (juce::Graphics& g, juce::Rectangle<float> plot, float scale,
                    bool sharpnessOnly, presentation::Context presentation, bool live)
    {
        for (float proportion : { 0.25f, 0.5f, 0.75f })
        {
            g.setColour (COL_MUTED.withAlpha (0.12f));
            const float y = plot.getY() + proportion * plot.getHeight();
            g.drawLine (plot.getX(), y, plot.getX() + 4.0f * scale, y, 1.0f);
        }
        for (double seconds : { 3.0, 6.0 })
        {
            const float x = plot.getRight()
                          - static_cast<float> (seconds / historySeconds) * plot.getWidth();
            g.setColour (COL_MUTED.withAlpha (0.14f));
            g.drawLine (x, plot.getBottom() - 4.0f * scale, x, plot.getBottom(), 1.0f);
        }
        g.setFont (monoFont (presentation, typography::TextRole::axis,
                             typography::Composition::visualization));
        g.setColour (COL_TEXT_TERTIARY);
        const int y = juce::roundToInt (plot.getBottom());
        const int labelWidth = juce::roundToInt (30.0f * scale);
        const int labelHeight = juce::roundToInt (10.0f * scale);
        text_style::drawText (g, juce::String::fromUTF8 (u8"−6s"), juce::roundToInt (plot.getX()), y,
                    labelWidth, labelHeight,
                    juce::Justification::centredLeft);
        text_style::drawText (g, juce::String::fromUTF8 (u8"−3s"), juce::roundToInt (plot.getCentreX()) - labelWidth / 2, y,
                    labelWidth, labelHeight,
                    juce::Justification::centred);
        text_style::drawText (g, live ? "NOW" : "LAST", juce::roundToInt (plot.getRight()) - labelWidth, y,
                    labelWidth, labelHeight,
                    juce::Justification::centredRight);
        if (sharpnessOnly)
        {
            text_style::drawText (g, "3", 0, juce::roundToInt (plot.getY()) - labelHeight / 2,
                        juce::roundToInt (plot.getX()) - 3, labelHeight,
                        juce::Justification::centredRight);
            text_style::drawText (g, "1.5", 0, juce::roundToInt (plot.getCentreY()) - labelHeight / 2,
                        juce::roundToInt (plot.getX()) - 3, labelHeight,
                        juce::Justification::centredRight);
            text_style::drawText (g, "0", 0, juce::roundToInt (plot.getBottom()) - labelHeight,
                        juce::roundToInt (plot.getX()) - 3, labelHeight,
                        juce::Justification::centredRight);
        }
    }

    template <typename ValueFn>
    void paintSeries (juce::Graphics& g, const KirinAbsoluteBatch& batch,
                      juce::Rectangle<float> plot, juce::Colour colour,
                      double minimum, double maximum,
                      float bandTop, float bandBottom,
                      float scale, ValueFn valueFor)
    {
        if (batch.count == 0u)
            return;
        const auto band = valueBand (plot, bandTop, bandBottom);
        curve_runs::Trace path;
        juce::Point<float> lastPoint;
        unsigned pointsInRun = 0;
        const auto newest = batch.latest.presentation_end_samples;
        const auto rate = static_cast<double> (batch.latest.sample_rate);
        const auto paintIsolatedPoint = [&]
        {
            if (pointsInRun != 1u) return;
            const float glowDiameter = 5.2f * scale;
            const float coreDiameter = 2.4f * scale;
            g.setColour (colour.withAlpha (0.20f));
            g.fillEllipse (lastPoint.x - glowDiameter * 0.5f, lastPoint.y - glowDiameter * 0.5f,
                           glowDiameter, glowDiameter);
            g.setColour (colour.withAlpha (0.96f));
            g.fillEllipse (lastPoint.x - coreDiameter * 0.5f, lastPoint.y - coreDiameter * 0.5f,
                           coreDiameter, coreDiameter);
        };
        for (uint32_t index = 0u; index < batch.count; ++index)
        {
            const auto& frame = batch.frames[index];
            const auto value = displayValueOrFloor (valueFor (frame), minimum);
            const auto age = static_cast<double> (newest - frame.presentation_end_samples) / rate;
            const float x = plot.getRight()
                          - static_cast<float> (age / historySeconds) * plot.getWidth();
            const juce::Point<float> point { x, yFor (value, minimum, maximum, band) };
            if (index > 0u)
            {
                const auto& last = batch.frames[index - 1u];
                if (frame.presentation_end_samples - last.presentation_end_samples != frame.aperture_samples
                    || frame.state_epoch_samples != last.state_epoch_samples || frame.generation != last.generation)
                {
                    paintIsolatedPoint();
                    path.gap();
                    pointsInRun = 0;
                }
            }
            path.add (point);
            ++pointsInRun;
            lastPoint = point;
        }
        paintIsolatedPoint();
        g.setColour (colour.withAlpha (0.94f));
        g.strokePath (path.path(), juce::PathStrokeType (1.15f * scale,
                                                  juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    }

    void paintTimeline (juce::Graphics& g, juce::Rectangle<float> plot, float scale, const PaintState& state)
    {
        if (state.sharpnessOnly)
        {
            paintSeries (g, state.batch, plot, COL_SPECTRUM_POST,
                         sharpnessMinimum, sharpnessMaximum, 0.0f, 1.0f, scale,
                         [] (const KirinAbsoluteView& frame) { return frame.sharpness; });
            return;
        }

        paintSeries (g, state.batch, plot, COL_SPECTRUM_POST,
                     lufsMinimum, lufsMaximum,
                     ui_contract::absoluteLufsBandTop,
                     ui_contract::absoluteLufsBandBottom, scale,
                     [] (const KirinAbsoluteView& frame) { return frame.lufs_m; });
        paintSeries (g, state.batch, plot, COL_SPECTRUM_DELTA,
                     peakMinimum, peakMaximum,
                     ui_contract::absolutePeakBandTop,
                     ui_contract::absolutePeakBandBottom, scale,
                     [] (const KirinAbsoluteView& frame) { return frame.true_peak; });
        paintSeries (g, state.batch, plot, COL_SHARPNESS,
                     sharpnessMinimum, sharpnessMaximum,
                     ui_contract::absoluteSharpnessBandTop,
                     ui_contract::absoluteSharpnessBandBottom, scale,
                     [] (const KirinAbsoluteView& frame) { return frame.sharpness; });
    }
}

void paint (juce::Graphics& g, juce::Rectangle<float> bounds, const PaintState& state)
{
    const float scale = spectrum_geometry::visualScaleFor (bounds);
    auto outer = absoluteOuterPlot (bounds, scale);
    auto header = outer.removeFromTop ((scale > 1.1f ? 23.0f : 17.0f) * scale);
    paintHeader (g, header, scale, state);
    auto plot = outer;
    plot.removeFromBottom (10.0f * scale);
    surface_material::paintObservationWell (g, plot);
    paintAxes (g, plot, scale, state.sharpnessOnly, state.presentation, state.signalActive && ! state.waitingForFresh && ! state.warmingHeld);

    const bool held = ! state.signalActive || state.waitingForFresh || state.warmingHeld;
    if (held || ! state.haveBatch || state.batch.count == 0u)
    {
        // Retain already measured history beneath the stopped or waiting status.
        const bool kept = held && state.haveBatch && state.batch.count > 0u;
        if (kept)
            stopped_history::paintDimmed (g, [&] { paintTimeline (g, plot, scale, state); });
        const auto inactive = state.sharpnessOnly ? "INACTIVE / POST SHARPNESS"
                                                  : "INACTIVE / POST ABSOLUTE";
        const auto status = ! state.signalActive ? juce::String (inactive)
            : state.warmingHeld ? juce::String ("LAST MEASUREMENT HELD")
            : state.waitingForFresh && state.batch.latest.status == KIRIN_SPECTRUM_ACTIVE
                  ? juce::String ("PREPARING ANALYSIS")
            : state.haveBatch ? statusText (state.batch.latest.status, state.analysisOwnerNames)
                              : juce::String ("PREPARING ANALYSIS");
        if (kept)
        {
            stopped_history::paintNote (g, plot, state.presentation, status, state.signalActive);
            return;
        }
        g.setFont (monoFont (state.presentation, typography::TextRole::status,
                             typography::Composition::visualization));
        g.setColour (COL_TEXT_TERTIARY);
        text_style::draw (g, status, plot.toNearestInt(), state.presentation,
                          typography::TextRole::status, juce::Justification::centred,
                          2, typography::Composition::visualization);
        return;
    }
    paintTimeline (g, plot, scale, state);
}
}
