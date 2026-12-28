#pragma once

#include <cmath>

#include <juce_graphics/juce_graphics.h>

#include "HyphaSpectrumUiContract.h"
#include "HyphaUiContract.h"
#include "kirin_hypha_ffi.h"

namespace hypha::spectrum_geometry
{
    inline float bandCentreNormalisedX (size_t index) noexcept
    {
        return (static_cast<float> (index) + 0.5f)
             / static_cast<float> (KIRIN_SPECTRUM_BAND_COUNT);
    }

    inline float clampToBandCentreRange (float position) noexcept
    {
        return juce::jlimit (bandCentreNormalisedX (0u),
                             bandCentreNormalisedX (KIRIN_SPECTRUM_BAND_COUNT - 1u),
                             position);
    }

    inline float bandPositionForNormalisedX (float position) noexcept
    {
        return juce::jlimit (
            0.0f, static_cast<float> (KIRIN_SPECTRUM_BAND_COUNT - 1u),
            clampToBandCentreRange (position)
                * static_cast<float> (KIRIN_SPECTRUM_BAND_COUNT) - 0.5f);
    }

    // All three displays snap the same near-centre interval to the lower bin.
    // Never interpolate a replacement carried by an unavailable neighbour.
    constexpr float effectiveProbeBlend (float blend) noexcept
    {
        return blend < 0.0001f ? 0.0f : blend;
    }

    inline float visualScaleFor (juce::Rectangle<float> bounds) noexcept
    {
        return ui_contract::spectrumVisualScale (juce::roundToInt (bounds.getWidth()));
    }

    // 100% is view-only. FREQ's channel modes, M/S, PSB and MARK, and SHARP's channel modes, are
    // chosen at 125% and above: at 100% they have no bounds, so nothing paints, hits or explains
    // them, and the plot takes their rows and FREQ's right-hand absolute axis.
    inline bool viewOnly (float visualScale) noexcept { return visualScale < 1.1f; }
    constexpr float viewOnlyRightInset = 6.0f;
    constexpr float historyClockWidth = 36.0f;

    // 150%（125% を含む）は縦が短い。上下の余白を詰めて、Δ の図の高さを画面の 45% にする。
    inline bool shortBody (float visualScale) noexcept { return ! viewOnly (visualScale) && visualScale < 1.6f; }

    inline juce::Rectangle<float> plotBoundsFor (juce::Rectangle<float> bounds) noexcept
    {
        const float scale = visualScaleFor (bounds);
        const float rightInset = viewOnly (scale) ? viewOnlyRightInset
                                                  : (float) ui_contract::spectrumPlotRightInset;
        return bounds.withTrimmedLeft ((float) ui_contract::spectrumPlotLeftInset * scale)
                     .withTrimmedRight (rightInset * scale)
                     .withTrimmedTop ((shortBody (scale) ? 2.0f : (float) ui_contract::spectrumPlotTopInset) * scale)
                     .withTrimmedBottom ((shortBody (scale) ? 9.5f : (float) ui_contract::spectrumPlotBottomInset) * scale);
    }

    // Δ の図の上は 2 段（帯域の釦の段と、AVG・RAW・SHAPE の段）。
    inline float curveHeaderHeight (float scale) noexcept
    { return shortBody (scale) ? 27.8f * scale : juce::jmax (33.0f, 31.0f * scale); }

    inline float focusTrailHeightFor (juce::Rectangle<float> bounds) noexcept
    {
        const auto scale = visualScaleFor (bounds);
        const auto preferred = ui_contract::spectrumFocusTrailHeight (scale);
        if (viewOnly (scale)) return preferred;
        // A short body still leaves a plot to point at. Only the drawing height changes;
        // the Trail retains the same six seconds of exact observations.
        const auto available = plotBoundsFor (bounds).getHeight() - curveHeaderHeight (scale)
            - (ui_contract::spectrumFocusTrailAxisGap + 12.0f) * scale;
        return juce::jlimit (0.0f, preferred, available);
    }

    inline juce::Rectangle<float> dataPlotBoundsFor (juce::Rectangle<float> bounds,
                                                    bool reserveFocusTrail = false, float rangeDb = 96.0f,
                                                    bool absolute = true) noexcept
    {
        const float scale = visualScaleFor (bounds);
        auto plot = plotBoundsFor (bounds);
        if (rangeDb >= 120.0f && scale < 1.375f && absolute)
            plot.removeFromLeft (14.0f * scale);
        // 軸は左の 1 本だけ。図は右の端まで広げる。
        if (! viewOnly (scale))
            plot.setRight (bounds.getRight() - 12.0f * scale);
        if (! viewOnly (scale))
            plot.removeFromTop (absolute // POST だけの時の釦は 1 段。図を上へ広げる。
                ? (float) (ui_contract::spectrumChannelModeTop + ui_contract::spectrumChannelModeHeight + 5) * scale
                : curveHeaderHeight (scale));
        if (reserveFocusTrail && scale > 1.1f)
        {
            plot.removeFromBottom (
                focusTrailHeightFor (bounds)
                + ui_contract::spectrumFocusTrailAxisGap * scale);
        }
        return plot;
    }

    inline juce::Rectangle<float> focusTrailBoundsFor (
        juce::Rectangle<float> bounds) noexcept
    {
        const float scale = visualScaleFor (bounds);
        auto region = plotBoundsFor (bounds);
        if (scale > 1.1f)
        {
            region.removeFromTop (18.0f * scale);
            return region.removeFromBottom (focusTrailHeightFor (bounds));
        }
        const float inset = ui_contract::spectrumFocusTrailInset * scale;
        return region.removeFromBottom (ui_contract::spectrumFocusTrailHeight (scale))
                     .reduced (inset, 0.0f);
    }

    // カーソルの読みの札は図の中に出す（上の釦と RAW・SHAPE・凡例の行に重ねない）。
    // 指の読みの札は図の上端に置く（中ほどの線を隠さない）。指している間だけ角の凡例を覆う。
    // POST だけの図は上の釦が 1 段なので、比べる図より高い所から始まる。
    constexpr float plotLegendRow = 22.0f;

    inline float readoutTop (float scale, bool absolute = false) noexcept
    {
        if (viewOnly (scale)) return 17.0f * scale;
        // 差の図は中央の 0 dB の線が読む所。200% は図が低いので、帯は上端に置き、中央へ下げない。
        if (! absolute) return curveHeaderHeight (scale) + 3.0f * scale;
        // POST だけの図の一番上の行は単位・線の名と右の「0 dBFS」。値の帯はその下に出して、字を隠さない。
        return (float) (ui_contract::spectrumChannelModeTop + ui_contract::spectrumChannelModeHeight + 5) * scale
            + juce::jmax (3.0f * scale, plotLegendRow);
    }

    inline juce::Rectangle<float> readoutBoundsFor (juce::Rectangle<float> plot,
                                                     float scale,
                                                     bool expanded,
                                                     bool focusLocked,
                                                     bool absolute = false) noexcept
    {
        const int logicalWidth = expanded ? ui_contract::spectrumExpandedReadoutWidth
                               : focusLocked ? ui_contract::spectrumFocusReadoutWidth
                                             : ui_contract::spectrumHoverReadoutWidth;
        return { plot.getRight() - (float) logicalWidth * scale,
                 plot.getY() + readoutTop (scale, absolute),
                 (float) logicalWidth * scale,
                 (float) ui_contract::spectrumHoverReadoutHeight * scale };
    }

    inline juce::Rectangle<float> focusClearBoundsFor (juce::Rectangle<float> readout,
                                                        float scale) noexcept
    {
        return readout.removeFromRight ((float) ui_contract::spectrumFocusClearWidth * scale);
    }

    inline juce::Rectangle<float> averageBoundsFor (juce::Rectangle<float> outerPlot, float scale,
                                                    bool absolute = false) noexcept
    {
        if (viewOnly (scale)) return {};
        if (absolute) // POST だけの時は 1 段目の右端（比べる時の MARK の所）
            return { outerPlot.getRight() - (float) ui_contract::spectrumMarkWidth * scale,
                     outerPlot.getY() + (float) ui_contract::spectrumChannelModeTop * scale,
                     (float) ui_contract::spectrumMarkWidth * scale,
                     (float) ui_contract::spectrumChannelModeHeight * scale };
        // Δ の時は 2 段目の左の空き（右の端は「弱い帯域」の語の手前）。
        return { outerPlot.getX(), outerPlot.getY() + (shortBody (scale) ? 13.8f : 15.0f) * scale,
                 72.0f * scale, (shortBody (scale) ? 10.6f : 12.0f) * scale };
    }

    inline juce::Rectangle<float> midSideReadoutBoundsFor (juce::Rectangle<float> plot,
                                                            float scale,
                                                            bool expanded,
                                                            bool absolute = false) noexcept
    {
        const int logicalWidth = expanded ? ui_contract::spectrumExpandedReadoutWidth
                                          : ui_contract::spectrumMidSideCompactReadoutWidth;
        return { plot.getRight() - (float) logicalWidth * scale,
                 plot.getY() + readoutTop (scale, absolute),
                 (float) logicalWidth * scale,
                 (float) ui_contract::spectrumHoverReadoutHeight * scale };
    }

    inline juce::Rectangle<float> channelModeBoundsFor (size_t index,
                                                         juce::Rectangle<float> outerPlot,
                                                         float scale) noexcept
    {
        if (viewOnly (scale))
            return {};
        float x = outerPlot.getX();
        for (size_t preceding = 0; preceding < index; ++preceding)
            x += (float) (ui_contract::spectrumChannelModeWidths[preceding]
                        + ui_contract::spectrumChannelModeGap) * scale;
        return { x,
                 outerPlot.getY() + (float) ui_contract::spectrumChannelModeTop * scale,
                 (float) ui_contract::spectrumChannelModeWidths[index] * scale,
                 (float) ui_contract::spectrumChannelModeHeight * scale };
    }

    inline juce::Rectangle<float> displayModeBoundsFor (size_t index,
                                                         juce::Rectangle<float> outerPlot,
                                                         float scale) noexcept
    {
        if (viewOnly (scale))
            return {};
        float x = outerPlot.getX();
        for (size_t preceding = 0; preceding < index; ++preceding)
            x += (float) (ui_contract::spectrumDisplayModeWidths[preceding]
                        + ui_contract::spectrumChannelModeGap) * scale;
        return { x,
                 outerPlot.getY() + (float) ui_contract::spectrumChannelModeTop * scale,
                 (float) ui_contract::spectrumDisplayModeWidths[index] * scale,
                 (float) ui_contract::spectrumChannelModeHeight * scale };
    }

    inline juce::Rectangle<float> markBoundsFor (juce::Rectangle<float> outerPlot,
                                                  float scale) noexcept
    {
        if (viewOnly (scale))
            return {};
        return { outerPlot.getRight()
                    - (float) ui_contract::spectrumMarkWidth * scale,
                 outerPlot.getY() + (float) ui_contract::spectrumChannelModeTop * scale,
                 (float) ui_contract::spectrumMarkWidth * scale,
                 (float) ui_contract::spectrumChannelModeHeight * scale };
    }

    inline juce::Rectangle<float> deltaModeBoundsFor (juce::Rectangle<float> outerPlot,
                                                      float scale) noexcept
    {
        if (viewOnly (scale))
            return {};
        return { outerPlot.getRight()
                    - (float) ui_contract::spectrumDeltaModeWidth * scale,
                 outerPlot.getY()
                    + (shortBody (scale) ? 14.0f : (float) ui_contract::spectrumDeltaModeTop) * scale,
                 (float) ui_contract::spectrumDeltaModeWidth * scale,
                 (float) ui_contract::spectrumLegendHeight * scale };
    }

    inline juce::Rectangle<float> subviewBoundsFor (juce::Rectangle<float> outerPlot,
                                                     float scale) noexcept
    {
        if (viewOnly (scale))
            return {};
        return { outerPlot.getRight()
                    - (float) (ui_contract::spectrumMarkWidth
                             + ui_contract::spectrumSubviewGap
                             + ui_contract::spectrumSubviewWidth) * scale,
                 outerPlot.getY() + (float) ui_contract::spectrumChannelModeTop * scale,
                 (float) ui_contract::spectrumSubviewWidth * scale,
                 (float) ui_contract::spectrumChannelModeHeight * scale };
    }

    // LOW stands left of PSB: it changes what the same plot covers, as PSB changes what it shows.
    inline juce::Rectangle<float> lowBoundsFor (juce::Rectangle<float> outerPlot,
                                                 float scale) noexcept
    {
        if (viewOnly (scale))
            return {};
        return { outerPlot.getRight()
                    - (float) (ui_contract::spectrumMarkWidth
                             + ui_contract::spectrumSubviewGap
                             + ui_contract::spectrumSubviewWidth
                             + ui_contract::spectrumSubviewGap
                             + ui_contract::spectrumLowWidth) * scale,
                 outerPlot.getY() + (float) ui_contract::spectrumChannelModeTop * scale,
                 (float) ui_contract::spectrumLowWidth * scale,
                 (float) ui_contract::spectrumChannelModeHeight * scale };
    }

    inline juce::Rectangle<float> markClearBoundsFor (juce::Rectangle<float> mark,
                                                       float scale) noexcept
    {
        return mark.removeFromRight ((float) ui_contract::spectrumMarkClearWidth * scale);
    }

    inline float yForDeltaDb (float db, juce::Rectangle<float> plot) noexcept
    {
        const float range = KIRIN_SPECTRUM_DISPLAY_RANGE_DB;
        const float clipped = juce::jlimit (-range, range, db);
        return juce::jmap (clipped, range, -range, plot.getY(), plot.getBottom());
    }

    inline float xForFrequency (float hz, float minHz, float maxHz,
                                 juce::Rectangle<float> plot) noexcept
    {
        const float clipped = juce::jlimit (minHz, maxHz, hz);
        const float position = std::log (clipped / minHz) / std::log (maxHz / minHz);
        return juce::jmap (position, 0.0f, 1.0f, plot.getX(), plot.getRight());
    }

    inline float frequencyForNormalisedX (float position, float minHz,
                                           float maxHz) noexcept
    {
        return minHz * std::pow (maxHz / minHz, juce::jlimit (0.0f, 1.0f, position));
    }

    inline float normalisedXForFrequency (float hz, float minHz,
                                           float maxHz) noexcept
    {
        const float clipped = juce::jlimit (minHz, maxHz, hz);
        return std::log (clipped / minHz) / std::log (maxHz / minHz);
    }

    inline float frequencyForProbeNormalisedX (float position, float minHz,
                                                 float maxHz) noexcept
    {
        return frequencyForNormalisedX (clampToBandCentreRange (position), minHz, maxHz);
    }
}
