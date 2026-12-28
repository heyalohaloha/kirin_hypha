#include "HyphaDisplayNumber.h"
#include "HyphaMonotoneCurve.h"
#include "HyphaPerceptualPainter.h"
#include "HyphaStoppedHistory.h"
#include "HyphaHostAvailability.h"

#include "HyphaSpectrumGeometry.h"
#include "HyphaAnalysisUiText.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaLevelValueText.h"
#include "HyphaTextStyle.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hypha::perceptual_painter
{
namespace
{
    // 縦の目盛は出ている差の大きさに合わせる。

    double rangeFor (const perceptual_history::History& history) noexcept
    {
        double widest = 0.0;
        for (size_t index = 0; index < history.size(); ++index)
            widest = std::max (widest, std::abs (history.sampleAt (index).delta));
        for (const double range : { 0.25, 0.5, 1.0 })
            if (widest <= range * 0.9) return range;
        return 2.0;
    }

    juce::String axisText (double range)
    {
        return hypha::display_number::fixedAscii (range, range < 0.5 ? 2 : range < 1.0 ? 1 : 0);
    }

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
        if (status == KIRIN_SPECTRUM_UNAVAILABLE) return analysis_ui::cannotCompareStatus();
        if (status == KIRIN_SPECTRUM_IN_USE)
            return analysis_ui::slotsInUseStatus (analysisOwnerNames);
        return {};
    }

    juce::Rectangle<float> historyPlot (juce::Rectangle<float> outer, float scale)
    {
        // 見出しは 1 行。目盛の行は下の余白へ置き、残りは全部図にする。
        outer.removeFromTop (16.0f * scale);
        // 小さい画面でも「+0.25」の目盛が切れない幅を左に取る。
        if (scale <= 1.1f) outer.removeFromLeft (12.0f * scale);
        return outer;
    }

    float yForValue (double value, juce::Rectangle<float> plot, double range)
    {
        const auto clipped = juce::jlimit (-range, range, value);
        return juce::jmap (static_cast<float> (clipped),
                           static_cast<float> (range),
                           static_cast<float> (-range),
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
            g.setColour (COL_TEXT_TERTIARY);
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

        const auto signedValue = observatory::level_value_text::valueText (
            state.snapshot.delta_sharpness, 2, true);
        const bool large = scale > 1.1f;
        const auto base = monoFont (state.presentation, typography::TextRole::readout,
                                    typography::Composition::visualization);
        const auto face = large ? labelFont (base, base.getHeight() * 1.6f) : base;
        const float readoutWidth = text_style::shownWidth (face, signedValue + " acum") + 8.0f;
        g.setFont (labelFont (face, face.getHeight()));
        g.setColour (COL_SPECTRUM_DELTA_BR.withAlpha (0.98f));
        text_style::drawText (g, signedValue + " acum",
                    juce::Rectangle<float> (right - readoutWidth, outer.getY(),
                                            readoutWidth, (large ? 15.0f : 13.0f) * scale),
                    juce::Justification::centredRight, false);
    }

    // PRE と POST の今の値は、時刻の行の −3 s と右端の間に置く（線に重ねない）。
    void paintPair (juce::Graphics& g, juce::Rectangle<float> plot, float scale, const PaintState& state)
    {
        if (scale <= 1.1f || ! state.snapshotValid)
            return;
        g.setFont (monoFont (state.presentation, typography::TextRole::legend,
                             typography::Composition::visualization));
        auto room = juce::Rectangle<float> (plot.getCentreX() + 20.0f, plot.getBottom(),
                                            plot.getRight() - plot.getCentreX() - 56.0f, 11.0f * scale);
        const auto post = "POST " + hypha::display_number::fixedAscii (state.snapshot.post_sharpness, 2);
        const auto pre = "PRE " + hypha::display_number::fixedAscii (state.snapshot.pre_sharpness, 2);
        const auto gap = 16.0f;
        const auto postWidth = text_style::shownWidth (g.getCurrentFont(), post) + 4.0f;
        const auto preWidth = text_style::shownWidth (g.getCurrentFont(), pre) + 4.0f;
        if (preWidth + gap + postWidth > room.getWidth())
            return;
        room = room.withSizeKeepingCentre (preWidth + gap + postWidth, room.getHeight());
        g.setColour (COL_SPECTRUM_PRE);
        text_style::drawText (g, pre, room.removeFromLeft (preWidth), juce::Justification::centredLeft);
        g.setColour (COL_SPECTRUM_POST);
        text_style::drawText (g, post, room.removeFromRight (postWidth), juce::Justification::centredRight);
    }

    void paintAxes (juce::Graphics& g, juce::Rectangle<float> plot, float scale,
                    presentation::Context presentation, double range, bool live)
    {
        const float zeroY = yForValue (0.0, plot, range);
        g.setFont (monoFont (presentation, typography::TextRole::axis,
                             typography::Composition::visualization));
        g.setColour (COL_TEXT_TERTIARY);
        // 小数 2 桁の目盛も略さず入るよう、図の左の余白を全部使う。
        const int labelWidth = juce::jmax (juce::roundToInt (21.0f * scale), juce::roundToInt (plot.getX()) - 1);
        const int labelHeight = juce::roundToInt (10.0f * scale);
        text_style::drawText (g, "+" + axisText (range), 0, juce::roundToInt (plot.getY()) - 4,
                    labelWidth, labelHeight, juce::Justification::centredRight);
        text_style::drawText (g, "0", 0, juce::roundToInt (zeroY) - labelHeight / 2,
                    labelWidth, labelHeight, juce::Justification::centredRight);
        text_style::drawText (g, juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) + axisText (range), 0, juce::roundToInt (plot.getBottom()) - labelHeight + 3,
                    labelWidth, labelHeight, juce::Justification::centredRight);

        // 上下がどちらの向きかを図の中に一言で（値の良し悪しは言わない）。
        const auto side = plot.reduced (6.0f * scale, 3.0f * scale);
        text_style::drawText (g, "POST sharper", side.withHeight (float (labelHeight)), juce::Justification::centredLeft);
        text_style::drawText (g, "POST duller", side.withTop (side.getBottom() - float (labelHeight)), juce::Justification::centredLeft);

        for (double value : { -0.5 * range, 0.5 * range })
        {
            g.setColour (COL_MUTED.withAlpha (0.16f));
            const float y = yForValue (value, plot, range);
            g.drawLine (plot.getX(), y, plot.getX() + 4.0f * scale, y, 1.0f);
        }
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.48f));
        g.drawHorizontalLine (juce::roundToInt (zeroY), plot.getX(), plot.getRight());
        for (double seconds : { 3.0, 6.0 })
        {
            const float x = plot.getRight() - static_cast<float> (
                seconds / perceptual_history::historySeconds) * plot.getWidth();
            g.setColour (COL_MUTED.withAlpha (0.12f));
            g.drawLine (x, plot.getBottom() - 4.0f * scale, x, plot.getBottom(), 1.0f);
        }
        g.setColour (COL_TEXT_TERTIARY);
        // 縦の目盛の単位は 1 か所（時刻の行の左の余白）。
        // 右の「-6s」と 1 語に見えないように、余白を空ける。
        // 入らない幅では出さない（右上の値が単位を持つ。「…」にしない）。
        const int unitWidth = juce::jmax (juce::roundToInt (21.0f * scale), juce::roundToInt (plot.getX()) - 1)
            - juce::roundToInt (4.0f * scale);
        if (text_style::shownWidth (g.getCurrentFont(), "acum") <= static_cast<float> (unitWidth))
            text_style::drawText (g, "acum", 0, juce::roundToInt (plot.getBottom()), unitWidth, labelHeight,
                        juce::Justification::centredRight);
        text_style::drawText (g, juce::String::fromUTF8 (u8"−6s"), juce::roundToInt (plot.getX()),
                    juce::roundToInt (plot.getBottom()), 28, labelHeight,
                    juce::Justification::centredLeft);
        text_style::drawText (g, juce::String::fromUTF8 (u8"−3s"), juce::roundToInt (plot.getCentreX()) - 14,
                    juce::roundToInt (plot.getBottom()), 28, labelHeight,
                    juce::Justification::centred);
        text_style::drawText (g, live ? "NOW" : "LAST", juce::roundToInt (plot.getRight()) - 30,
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
        const double range = rangeFor (history);
        PlotPoints points;
        points.count = history.size();
        for (size_t index = 0; index < history.size(); ++index)
        {
            const float age = static_cast<float> (history.ageSecondsAt (index));
            const float x = plot.getRight()
                          - age / static_cast<float> (perceptual_history::historySeconds)
                                * plot.getWidth();
            points.values[index] = { x, yForValue (history.sampleAt (index).delta, plot, range) };
        }
        return points;
    }

    juce::Path smoothPath (const PlotPoints& points, size_t first, size_t end)
    {
        juce::Path path;
        if (first >= end || end > points.count)
            return path;
        path.startNewSubPath (points.values[first]);
        monotone_curve::appendThrough (path, { points.values.begin() + static_cast<std::ptrdiff_t> (first),
                                              points.values.begin() + static_cast<std::ptrdiff_t> (end) });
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
        const float zeroY = yForValue (0.0, plot, rangeFor (history));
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
    const auto plot = historyPlot (outer.withBottom (juce::jmin (outer.getBottom() + 10.0f * scale,
                                       // 100% は軸の字の下にも枠との余白を残す。
                                       bounds.getBottom() - (spectrum_geometry::viewOnly (scale) ? 15.0f : 10.0f) * scale) + 0.0f), scale);
    paintMode (g, outer, scale, state);
    paintHeader (g, outer, scale, state);
    surface_material::paintObservationWell (g, plot);
    // 止まった後は右端を「今」と言わない。
    // While blocked the scale is the empty one: a hidden history does not set it.
    const double range = ! live_compare::isAuCycle (state.pairingLoopBlock) ? rangeFor (state.history) : 2.0;
    paintAxes (g, plot, scale, state.presentation, range, state.signalActive && state.snapshotValid);
    paintPair (g, plot, scale, state);

    if (! state.snapshotValid || state.history.empty())
    {
        // Stopped: the six seconds already measured stay, dimmed, under the status.
        const bool kept = (! state.signalActive || state.waitingForFresh) && ! state.history.empty()
            && ! live_compare::isAuCycle (state.pairingLoopBlock);
        if (kept)
            stopped_history::paintDimmed (g, [&] { paintHistory (g, plot, scale, state.history); });
        const auto text = ! state.signalActive ? juce::String ("INACTIVE")
            : state.waitingForFresh && state.snapshot.status == KIRIN_SPECTRUM_ACTIVE
                ? juce::String ("PREPARING ANALYSIS")
            : ! state.haveSnapshot && state.pairingLoopBlock != live_compare::LoopPairingBlock::none
                ? juce::String (pairing_loop_text::status (state.pairingLoopBlock)) : state.haveSnapshot
                            ? statusText (state.snapshot.status, state.analysisOwnerNames, state.pairingLoopBlock)
                                             : juce::String ("PREPARING ANALYSIS");
        if (kept && text.isNotEmpty())
            stopped_history::paintNote (g, plot, state.presentation, text, state.signalActive);
        else if (text.isNotEmpty())
        {
            g.setColour (COL_TEXT_TERTIARY);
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
