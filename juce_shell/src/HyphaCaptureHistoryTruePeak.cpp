#include "HyphaDisplayNumber.h"
#include "HyphaCaptureHistoryTruePeak.h"
#include "HyphaAxisLabels.h"

#include "HyphaHistoryInspection.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

#include <array>
#include <cmath>
#include <limits>

namespace hypha::capture_history::true_peak
{
juce::Rectangle<float> overlayFor (juce::Rectangle<float> sharedPlot) noexcept
{
    const auto maximumHeight = juce::jmax (1.0f, sharedPlot.getHeight() - 8.0f);
    const auto height = juce::jlimit (juce::jmin (48.0f, maximumHeight), maximumHeight,
                                      sharedPlot.getHeight() * 0.42f);
    return sharedPlot.withTop (sharedPlot.getBottom() - height);
}

float yFor (juce::Rectangle<float> overlay, double value) noexcept
{
    const auto normalized = juce::jlimit (0.0, 1.0, (value - axisBottom) / (axisTop - axisBottom));
    return overlay.getBottom() - static_cast<float> (normalized) * overlay.getHeight();
}

void paintEvents (juce::Graphics& g,
                  juce::Rectangle<float> sharedPlot,
                  const std::vector<KirinMeterHistoryEntry>& history,
                  const time_history::HistoryAxis& axis,
                  const TruePeakSummary& summary,
                  double sampleRate)
{
    // A window whose TP stays at or below -1 dBTP adds nothing, not even the reference line.
    if (! summary.available || summary.eventIndices.empty())
        return;
    // 図の上端の短い印だけ（三角の列と第 2 の軸は置かない）。0 dBTP 超えは明るく長く。
    const auto y = markY (sharedPlot);
    float last = -100.0f;
    bool lastStrong = false;
    for (const auto index : summary.eventIndices)
    {
        if (index >= history.size())
            continue;
        const auto value = history[index].true_peak.max;
        if (! std::isfinite (value))
            continue;
        const auto x = sharedPlot.getX()
                     + static_cast<float> (normalizedHistoryX (
                           history, axis, history[index], index, sampleRate))
                       * sharedPlot.getWidth();
        const auto strong = history_inspection::strongPeak (value);
        if (x - last < 6.0f && (lastStrong || ! strong))
            continue; // 重なる印は 1 つ
        last = x; lastStrong = strong;
        g.setColour (strong ? COL_TRUE_PEAK_BR : COL_TRUE_PEAK.withAlpha (0.66f));
        const auto height = strong ? 9.0f : 6.0f;
        g.fillRoundedRectangle (x - 1.25f, y - height * 0.5f, 2.5f, height, 1.25f);
    }
}

std::optional<std::size_t> hitEvent (juce::Rectangle<float> sharedPlot,
                                     const std::vector<KirinMeterHistoryEntry>& history,
                                     const time_history::HistoryAxis& axis,
                                     const TruePeakSummary& summary,
                                     double sampleRate, juce::Point<float> position)
{
    if (! summary.available) return std::nullopt;
    std::optional<std::size_t> nearest;
    auto distance = std::numeric_limits<float>::max();
    for (const auto index : summary.eventIndices)
    {
        if (index >= history.size() || ! std::isfinite (history[index].true_peak.max)) continue;
        const auto x = sharedPlot.getX()
                     + static_cast<float> (normalizedHistoryX (history, axis, history[index], index, sampleRate))
                       * sharedPlot.getWidth();
        const auto y = markY (sharedPlot);
        const auto dx = std::abs (position.x - x), dy = std::abs (position.y - y);
        if (dx > eventHit * 0.5f || dy > eventHit * 0.5f) continue;
        if (dx < distance) { distance = dx; nearest = index; }
    }
    return nearest;
}

void paintAxis (juce::Graphics& g, const Layout& layout, presentation::Context presentation)
{
    constexpr std::array<double, 5> ticks { 3.0, 2.0, 1.0, 0.0, -1.0 };
    const auto overlay = overlayFor (layout.sharedPlot);
    g.setFont (monoFont (presentation, typography::TextRole::historyAxis,
                         typography::Composition::visualization));
    g.setColour (COL_TRUE_PEAK.withAlpha (0.86f));
    // The header already names TP; a second title above +3 intrudes into it.
    // +3 and -1 (the ends) and 0 first; numbers that would overlap are left out.
    std::vector<float> centres;
    for (const auto tick : ticks) centres.push_back (static_cast<float> (yFor (overlay, tick)));
    const auto named = axis_labels::named (centres, { 0, 4, 3, 1, 2 }, 15.0f);
    for (std::size_t index = 0; index < ticks.size(); ++index)
    {
        const auto tick = ticks[index];
        // A short overlay keeps the ends and 0; a tall one names every dB.
        if (overlay.getHeight() < 70.0f && (tick == 1.0 || tick == 2.0))
            continue;
        const auto y = juce::roundToInt (yFor (overlay, tick));
        g.setColour (COL_TRUE_PEAK.withAlpha (tick == 0.0 ? 0.42f : 0.20f));
        g.drawHorizontalLine (y, layout.sharedPlot.getRight() - 5.0f,
                              layout.sharedPlot.getRight());
        if (! named[index]) continue;
        g.setColour (tick == 0.0 ? COL_TRUE_PEAK.withAlpha (0.86f) : COL_TEXT_TERTIARY);
        const auto label = tick > 0.0 ? "+" + hypha::display_number::fixedAscii (tick, 0) : hypha::display_number::fixedAscii (tick, 0);
        text_style::drawText (g, label, layout.truePeakLabels.getX(), y - 7,
                              layout.truePeakLabels.getWidth(), 14,
                              juce::Justification::centredLeft);
    }
}
}
