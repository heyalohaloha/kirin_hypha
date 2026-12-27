#include "HyphaMonoSumPainter.h"
#include "HyphaCurveRuns.h"
#include "HyphaSpaceAppearance.h"

#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace hypha::mono_sum_curve
{
namespace
{
    constexpr float kTopDb = 0.0f;
    constexpr float kMidDb = KIRIN_MONO_SUM_DISPLAY_MIDPOINT_DB;
    constexpr float kFloorDb = KIRIN_MONO_SUM_DISPLAY_FLOOR_DB;

    struct AxisTick
    {
        float hz;
        const char* label;
    };
    constexpr std::array<AxisTick, 4> kAxisTicks {{
        { 10.0f, "10" }, { 100.0f, "100" }, { 1'000.0f, "1k" }, { 10'000.0f, "10k" },
    }};

    float xForBand (size_t index, juce::Rectangle<float> plot) noexcept
    {
        const auto position = ((float) index + 0.5f) / (float) KIRIN_MONO_SUM_BAND_COUNT;
        return juce::jmap (position, plot.getX(), plot.getRight());
    }

    float xForHz (float hz, juce::Rectangle<float> plot) noexcept
    {
        const float ratio = KIRIN_MONO_SUM_MAX_HZ / KIRIN_MONO_SUM_MIN_HZ;
        const auto position = std::log (hz / KIRIN_MONO_SUM_MIN_HZ) / std::log (ratio);
        return juce::jmap (juce::jlimit (0.0f, 1.0f, position), plot.getX(), plot.getRight());
    }

    void drawFrequencyLabels (juce::Graphics& g, juce::Rectangle<float> plot, float rowTop,
                              presentation::Context presentation)
    {
        g.setFont (monoFont (presentation, typography::TextRole::axis,
                             typography::Composition::visualization));
        g.setColour (COL_TEXT_TERTIARY);
        for (const auto& tick : kAxisTicks)
        {
            // The 10 Hz tick sits on the plot's left edge, so its label is kept inside the plot
            // instead of hanging back into the value gutter.
            const auto left = juce::jlimit (plot.getX(), plot.getRight() - 28.0f,
                                            xForHz (tick.hz, plot) - 14.0f);
            text_style::drawText (g, tick.label,
                        juce::Rectangle<float> { left, rowTop, 28.0f, 12.0f }.toNearestInt(),
                        juce::Justification::centred);
        }
        // The axis unit, once, at the right end; "10k" keeps clear of it.
        const auto lastRight = xForHz (kAxisTicks.back().hz, plot) + 9.0f;
        const auto unitLeft = juce::jmax (lastRight, plot.getRight() - 16.0f);
        text_style::drawText (g, "Hz",
                    juce::Rectangle<float> { unitLeft, rowTop, 16.0f, 12.0f }.toNearestInt(),
                    juce::Justification::centredRight);
    }

    void drawScale (juce::Graphics& g, juce::Rectangle<float> plot, bool compact,
                    presentation::Context presentation)
    {
        // Keep the dB ruler at the rim. The lighter middle mark is the scale
        // divider; it is not part of the measured trace.
        struct ScaleMark
        {
            float db;
            const char* label;
            float thickness;
        };
        const std::array<ScaleMark, 3> lines {{
            { kTopDb, "0", 0.8f },
            { kMidDb, "-6", 0.6f },
            { kFloorDb, "-24", 0.8f },
        }};

        g.setColour (COL_TEXT_TERTIARY.withAlpha (0.55f));
        g.drawLine (plot.getX(), yForDb (kTopDb, plot), plot.getRight(), yForDb (kTopDb, plot), 1.0f);
        g.setColour (COL_MUTED.withAlpha (0.42f));
        const auto tick = space_appearance::edgeTickLength (plot.getWidth());
        for (const auto& line : lines)
        {
            const auto y = yForDb (line.db, plot);
            g.drawLine (plot.getX(), y, plot.getX() + tick, y, line.thickness);
            g.drawLine (plot.getRight() - tick, y, plot.getRight(), y, line.thickness);
        }
        // The smallest size shows MONO on its own, so it is the size that most needs the scale.
        // Labels are drawn at every size; only the gutter they sit in is narrower.
        g.setFont (monoFont (presentation, typography::TextRole::axis,
                             typography::Composition::visualization));
        g.setColour (COL_TEXT_TERTIARY);
        const float gutter = compact ? 18.0f : 26.0f;
        for (const auto& line : lines)
        {
            const auto y = yForDb (line.db, plot);
            // The floor label is held inside the plot so it does not collide with the frequency
            // row directly under it.
            const auto top = juce::jlimit (plot.getY() - 7.0f, plot.getBottom() - 14.0f, y - 7.0f);
            text_style::drawText (g, line.label,
                        juce::Rectangle<float> { plot.getX() - gutter - 3.0f, top, gutter, 14.0f }
                            .toNearestInt(),
                        juce::Justification::centredRight);
        }
    }

    /// Below `approximateBelowHz` one observation holds fewer than three cycles. Those bands keep
    /// their values; only their line and fill are drawn a little fainter (the manual says why).
    /// The change is one gradient: strips drawn side by side overlap on a screen whose scale is
    /// not whole, and every seam shows as a bright line.
    struct Fade
    {
        float start = 0.0f, end = 0.0f;
        bool shown = false;
        juce::ColourGradient ink (juce::Colour colour, float faint, float full) const
        { return { colour.withAlpha (faint), start, 0.0f, colour.withAlpha (full), end, 0.0f, false }; }
    };
    Fade fadeBelow (float approximateBelowHz, juce::Rectangle<float> plot)
    {
        if (! (approximateBelowHz > KIRIN_MONO_SUM_MIN_HZ) || approximateBelowHz >= KIRIN_MONO_SUM_MAX_HZ)
            return {};
        const auto centre = xForHz (approximateBelowHz, plot);
        return { centre - 15.0f, centre + 15.0f, true };
    }
    void setInk (juce::Graphics& g, const Fade& fade, float alpha)
    {
        if (fade.shown) g.setGradientFill (fade.ink (COL_SPECTRUM_POST, alpha * mono_sum_curve::approximateStrength, alpha));
        else g.setColour (COL_SPECTRUM_POST.withAlpha (alpha));
    }

    void fillArea (juce::Graphics& g, const juce::Path& path, const Fade& fade,
                   float top, float bottom, float startAlpha, float endAlpha)
    {
        if (top >= bottom) return;
        const juce::Graphics::ScopedSaveState saved (g);
        g.setGradientFill ({ COL_SPECTRUM_POST.withAlpha (startAlpha), 0.0f, top,
                             COL_SPECTRUM_POST.withAlpha (endAlpha), 0.0f, bottom, false });
        g.fillPath (path);
        if (fade.shown)
        {
            // The panel laid back over the fill takes away the same share of its light.
            const juce::Colour panel { 0xff171410 };
            g.setGradientFill (fade.ink (panel, 1.0f - mono_sum_curve::approximateStrength, 0.0f));
            g.fillPath (path);
        }
    }

    // A narrow group occupies its measured band widths. The two fills meet at the
    // measured contour, so both 0 dB and the display floor have a visible area.
    void drawIsland (juce::Graphics& g, juce::Rectangle<float> plot,
                     const std::vector<juce::Point<float>>& run, const Fade& fade, float strength)
    {
        const auto halfBand = 0.5f * plot.getWidth() / KIRIN_MONO_SUM_BAND_COUNT;
        const auto left = run.front().x - halfBand, right = run.back().x + halfBand;
        const auto contour = [&] (float edge) {
            juce::Path path;
            const auto corner = [=] (float y) { return juce::jlimit (-halfBand, halfBand, edge - y); };
            path.startNewSubPath (left, edge);
            path.lineTo (left, run.front().y + corner (run.front().y));
            path.quadraticTo (left, run.front().y, run.front().x, run.front().y);
            monotone_curve::appendThrough (path, run);
            path.quadraticTo (right, run.back().y, right, run.back().y + corner (run.back().y));
            path.lineTo (right, edge);
            path.closeSubPath();
            return path;
        };
        const auto lower = contour (plot.getBottom());
        fillArea (g, contour (plot.getY()), fade, plot.getY(), plot.getBottom(),
                  0.08f * strength, 0.22f * strength);
        fillArea (g, lower, fade, lower.getBounds().getY(), plot.getBottom(),
                  0.58f * strength, 0.08f * strength);
    }

    /// A band without a measurement breaks the contour. Choose its presentation
    /// locally so a missing band cannot switch the whole chart to columns.
    void drawRuns (juce::Graphics& g, juce::Rectangle<float> plot,
                   const std::array<float, KIRIN_MONO_SUM_BAND_COUNT>& values, float strokeWidth,
                   bool showLoss, const Fade& fade)
    {
        std::vector<juce::Point<float>> run;
        const auto flush = [&] {
            if (run.empty())
                return;
            // Up to two octaves of third-octave bands would read as a short dash.
            if (run.size() <= 6u)
                drawIsland (g, plot, run, fade, showLoss ? 1.0f : mono_sum_curve::heldAlpha);
            else
            {
                const auto curve = curve_runs::through (run);
                if (showLoss)
                {
                    // What the mono sum takes away: the area between 0 dB and the curve.
                    auto loss = curve;
                    const auto zero = yForDb (kTopDb, plot);
                    loss.lineTo (run.back().x, zero);
                    loss.lineTo (run.front().x, zero);
                    loss.closeSubPath();
                    fillArea (g, loss, fade, zero, plot.getBottom(), 0.16f, 0.44f);
                }
                g.strokePath (curve, juce::PathStrokeType (strokeWidth, juce::PathStrokeType::curved,
                                                           juce::PathStrokeType::rounded));
            }
            run.clear();
        };

        for (size_t band = 0u; band < KIRIN_MONO_SUM_BAND_COUNT; ++band)
        {
            const auto value = values[band];
            if (! std::isfinite (value))
            {
                flush();
                continue;
            }
            run.push_back ({ xForBand (band, plot), yForDb (value, plot) });
        }
        flush();
    }

    /// The live curve. A band with nothing to measure in this 100 ms observation (the rest between
    /// two drum hits, say) keeps the value it was last measured at for up to one second, drawn
    /// faintly, so the curve does not blink between hits. Unmeasured for longer, it breaks the
    /// line: nothing is invented, and the stored observations are never changed.
    void drawCurve (juce::Graphics& g, juce::Rectangle<float> plot, const KirinMeterSession& meter,
                    const mono_sum_history::History& history, float strokeWidth)
    {
        std::array<float, KIRIN_MONO_SUM_BAND_COUNT> measured {};
        std::array<float, KIRIN_MONO_SUM_BAND_COUNT> held {};
        held.fill (std::numeric_limits<float>::quiet_NaN());
        bool anyHeld = false;
        for (size_t band = 0u; band < KIRIN_MONO_SUM_BAND_COUNT; ++band)
        {
            measured[band] = meter.mono_sum_db[band];
            if (std::isfinite (measured[band]))
                continue;
            for (size_t index = history.size(); index-- > 0u;)
            {
                const auto& entry = history.at (index);
                if (entry.sampleRate == 0u || entry.observedFrames > meter.observed_frames)
                    continue;
                if ((double) (meter.observed_frames - entry.observedFrames) / (double) entry.sampleRate
                    > mono_sum_curve::holdSeconds)
                    break;
                if (std::isfinite (entry.db[band]))
                {
                    held[band] = entry.db[band];
                    anyHeld = true;
                    break;
                }
            }
        }
        const auto fade = fadeBelow (meter.mono_sum_approximate_below_hz, plot);
        if (anyHeld)
        {
            setInk (g, fade, mono_sum_curve::heldAlpha);
            drawRuns (g, plot, held, strokeWidth, false, fade);
        }
        setInk (g, fade, 1.0f);
        drawRuns (g, plot, measured, strokeWidth, true, fade);
    }
}

float yForDb (float db, juce::Rectangle<float> plot) noexcept
{
    const auto middle = plot.getY() + plot.getHeight() * 0.5f;
    if (! std::isfinite (db))
        return plot.getBottom();
    if (db >= kMidDb)
        return juce::jmap (juce::jlimit (kMidDb, kTopDb, db), kTopDb, kMidDb,
                           plot.getY(), middle);
    return juce::jmap (juce::jlimit (kFloorDb, kMidDb, db), kMidDb, kFloorDb,
                       middle, plot.getBottom());
}

bool hasBands (const KirinMeterSession& meter, bool available) noexcept
{
    return available && meter.channels == 2
        && meter.mono_sum_band_count == KIRIN_MONO_SUM_BAND_COUNT;
}

juce::String stateText (const KirinMeterSession& meter, bool available, bool compact)
{
    if (! available)
        return hypha::emDash();
    if (meter.channels == 1)
        return "MONO INPUT";
    // 5.1 and other layouts are not mono: say what this chart needs instead.
    if (meter.channels != 2)
        return compact ? "Stereo only" : "Stereo input required";
    return hasBands (meter, available) ? juce::String ("dB") : hypha::emDash();
}

void paint (juce::Graphics& g,
            juce::Rectangle<int> area,
            const KirinMeterSession& meter,
            const mono_sum_history::History& history,
            bool available,
            bool compact,
            bool showTitle,
            presentation::Context presentation)
{
    const bool bands = hasBands (meter, available);
    const auto state = stateText (meter, available, compact);
    if (showTitle)
    {
        auto title = area.removeFromTop (compact ? 12 : 15);
        if (! compact) area.removeFromTop (4); // the 0 beside the top line stands clear of the title
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (monoFont (presentation, typography::TextRole::legend,
                             typography::Composition::visualization));
        text_style::drawText (g, compact ? "MONO" : "MONO SUM", title, juce::Justification::centredLeft);
        g.setColour (bands ? COL_SPECTRUM_POST : COL_MUTED);
        // 右上は単位の席。値が無い理由は図の中央に 1 回だけ出す（「—」を 2 つ並べない）。
        text_style::drawText (g, state == hypha::emDash() ? juce::String ("dB") : state, title, juce::Justification::centredRight);
    }

    auto plot = area.reduced (0, compact ? 3 : 4).toFloat();
    plot = plot.withTrimmedLeft (compact ? 22.0f : 30.0f)
               .withTrimmedRight (compact ? 3.0f : 4.0f)
               .withTrimmedBottom (compact ? 12.0f : 13.0f);
    if (plot.getWidth() < 8.0f || plot.getHeight() < 8.0f)
        return;

    const auto curvePlot = plot;
    drawScale (g, curvePlot, compact, presentation);
    drawFrequencyLabels (g, curvePlot, curvePlot.getBottom() + 1.0f, presentation);
    if (! bands)
    {
        // 値が無い時は線を出さない（前の線が残ると、今の値に見える）。軸は残し、値が無い理由を中央に 1 つ出す。
        if (! compact || state == hypha::emDash())
        {
            g.setColour (COL_TEXT_SECONDARY);
            g.setFont (monoFont (presentation, typography::TextRole::status,
                                 typography::Composition::visualization));
            text_style::drawText (g, state == hypha::emDash() ? juce::String ("No input") : state,
                                  curvePlot.toNearestInt(), juce::Justification::centred);
        }
        return;
    }

    drawCurve (g, curvePlot, meter, history, compact ? 1.4f : 2.0f);
}
}
