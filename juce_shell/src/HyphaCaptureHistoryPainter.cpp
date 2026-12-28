#include "HyphaDisplayDecimal.h"
#include "HyphaCaptureHistoryPainter.h"
#include "HyphaLanguage.h"
#include "HyphaPlayFirstHint.h"
#include "HyphaAxisLabels.h"
#include "HyphaCaptureHistoryGeometry.h"
#include "HyphaCaptureHistoryTruePeak.h"

#include "HyphaChainActionPainter.h"
#include "HyphaChannelClipText.h"
#include "HyphaDisplayNumber.h"
#include "HyphaMonotoneCurve.h"
#include "HyphaLevelValueText.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"
#include "HyphaTimeAxisContract.h"
#include "HyphaHistoryInspection.h"
#include "HyphaLanguage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>
namespace hypha::capture_history
{
#include "HyphaCaptureHistoryHeader.h"
namespace
{
// 縦の目盛。POST は直近 60 秒の最大に合わせて動く（段が替わる時だけ）。Δ と既定は今までどおり。
struct LoudnessAxis
{
    LoudnessAxis (bool isDelta) noexcept : delta (isDelta), bottom (isDelta ? deltaLoudnessMinimum : absoluteLoudnessMinimum),
                                           top (isDelta ? deltaLoudnessMaximum : absoluteLoudnessMaximum) {}
    bool delta;
    double bottom, top;
};

LoudnessAxis axisForHistory (const std::vector<KirinMeterHistoryEntry>& history, bool delta) noexcept
{
    LoudnessAxis result (delta);
    if (delta)
    {
        DeltaReach reach;
        for (const auto& entry : history) reach.take (entry.lufs_m.mean);
        result.top = reach.value();
        result.bottom = -result.top;
        return result;
    }
    double highest = -200.0, lowest = 0.0;
    double over = -200.0; // 0 LUFS を超えた最大。超えた時だけ目盛の上端を 0 より上へ動かす。
    for (const auto& entry : history)
        if (std::isfinite (entry.lufs_m.mean) && entry.lufs_m.mean > -70.0f)
        {
            if (std::isfinite (entry.lufs_m.max) && entry.lufs_m.max > 0.0f)
                over = std::max (over, static_cast<double> (entry.lufs_m.max));
            highest = std::max (highest, static_cast<double> (entry.lufs_m.mean));
            lowest = std::min (lowest, static_cast<double> (entry.lufs_m.mean));
        }
    if (highest <= -200.0) return result;
    result.top = loudnessTop (highest, -200.0);
    result.bottom = result.top - (lowest < result.top - 24.0 ? 30.0 : 24.0);
    result.top = loudnessTop (highest, over); // 下端は変えず、上だけ伸ばす。
    return result;
}

float yForLoudness (juce::Rectangle<float> plot, double value, LoudnessAxis scale) noexcept
{
    const auto normalized = juce::jlimit (0.0, 1.0, (value - scale.bottom) / (scale.top - scale.bottom));
    return plot.getBottom() - static_cast<float> (normalized) * plot.getHeight();
}

}

float currentLabelWidth (const juce::String& text, bool inspection, presentation::Context presentation)
{
    constexpr auto visualization = typography::Composition::visualization;
    const auto font = monoFont (presentation, typography::TextRole::readout, visualization);
    const auto style = typography::resolve (presentation, typography::TextRole::readout, visualization);
    return std::max (inspection ? 88.0f : 72.0f,
                     (float) text_style::requiredWidth (font, text, style) + 8.0f);
}

namespace
{
void paintCurrentLoudness (juce::Graphics& g,
                           juce::Rectangle<float> plot,
                           const std::vector<KirinMeterHistoryEntry>& history,
                           LoudnessAxis scale,
                           bool held, bool stopped, bool suppressLiveValue,
                           presentation::Context presentation)
{
    if (history.empty())
        return;
    const auto value = history.back().lufs_m.mean;
    const auto hidden = suppressLiveValue && ! held;
    if (! hidden && ! std::isfinite (value))
        return;
    const auto y = hidden ? plot.getY() + 10.0f : yForLoudness (plot, value, scale);
    const auto inspection = plot.getWidth() >= 650.0f;
    const auto belowFloor = ! scale.delta && value < absoluteLoudnessMinimum;
    const auto displayValue = scale.delta ? observatory::level_value_text::levelDeltaDisplayValue (value) : value;
    const auto valueText = hidden ? juce::String ("---") : belowFloor
        ? juce::String ("< -36")
        : observatory::level_value_text::valueText (displayValue, 1, scale.delta);
    // HOLD 中の右端は、止めた時の最後の値。選んだ点の値は図の上の帯が「HOLD」と言って出す。
    const auto text = juce::String (held || stopped ? "LAST  " : "NOW  ") + valueText;
    const auto font = monoFont (presentation, typography::TextRole::readout,
                               typography::Composition::visualization);
    const auto labelHeight = inspection ? 18.0f : 15.0f;
    const auto labelWidth = currentLabelWidth (text, inspection, presentation);
    auto label = juce::Rectangle<float> (
        plot.getRight() - labelWidth - 4.0f,
        juce::jlimit (plot.getY() + 2.0f,
                      plot.getBottom() - labelHeight - 2.0f,
                      y - labelHeight * 0.5f),
        labelWidth, labelHeight);
    // 札はいま一番見たい線を隠さない側（線の上、無理なら下）へ逃がす。
    if (! hidden)
    {
        auto low = y, high = y;
        const auto share = juce::jmin (1.0f, (labelWidth + 8.0f) / plot.getWidth());
        const auto count = static_cast<std::size_t> (static_cast<float> (history.size()) * share) + 1u;
        for (auto k = history.size() > count ? history.size() - count : 0u; k < history.size(); ++k)
            if (std::isfinite (history[k].lufs_m.mean))
            {
                const auto at = yForLoudness (plot, history[k].lufs_m.mean, scale);
                low = std::max (low, at); high = std::min (high, at);
            }
        const auto above = high - labelHeight - 8.0f;
        // 低い図（200% の数字の 2 段）は下に ▲ があるので、線の下へは逃がさず上端に置く。
        label.setY (plot.getHeight() < 80.0f ? plot.getY() - 2.0f : above >= plot.getY() + 2.0f ? above
                                                : std::min (low + 8.0f, plot.getBottom() - labelHeight - 2.0f));
    }
    g.setColour (BG.withAlpha (0.88f));
    g.fillRoundedRectangle (label, 3.0f);
    g.setColour ((stopped ? COL_MUTED : COL_SPECTRUM_POST).withAlpha (0.48f));
    g.drawRoundedRectangle (label, 3.0f, 0.7f);
    g.setColour (stopped ? COL_TEXT_SECONDARY : COL_OBSERVATORY_VALUE);
    g.setFont (monoFont (presentation, typography::TextRole::readout,
                         typography::Composition::visualization));
    text_style::drawText (g, text, label.toNearestInt().reduced (3, 0),
                juce::Justification::centredRight);
}

juce::String relativeTimeText (double seconds)
{
    return seconds < 0.05 ? "NOW" : display_number::withMinus ("-" + hypha::display_number::fixedAscii (seconds, 1)) + " s";
}

// 音が来ていない間の図を、黙った空のままにしない。値が 1 つでも残っていれば出さない。
void paintNoInput (juce::Graphics& g, juce::Rectangle<float> plot, const std::vector<KirinMeterHistoryEntry>& history,
                   presentation::Context presentation)
{
    for (const auto& entry : history)
        if (std::isfinite (entry.lufs_m.mean) || std::isfinite (entry.true_peak.max)) return;
    g.setColour (COL_TEXT_SECONDARY);
    g.setFont (monoFont (presentation, typography::TextRole::status, typography::Composition::visualization));
    text_style::drawText (g, "No input", plot.toNearestInt(), juce::Justification::centred);
}

juce::String measuredText (double value, bool delta = false)
{
    if (! std::isfinite (value))
        return "---";
    const auto shown = display_decimal::rounded (value, 1);
    return (delta && shown >= 0.0 ? "+" : "") + hypha::display_number::fixedAscii (shown == 0.0 ? 0.0 : shown, 1);
}

const KirinChainPoint* chainAtExactEndpoint (const chain_action::View& view,
                                             const KirinMeterHistoryEntry& entry) noexcept
{
    if (! view.visible()) return nullptr;
    for (const auto& point : *view.points)
        if (point.post_observed == entry.last_observed_frames
            && point.post_run == entry.run_id
            && point.post_epoch == entry.measurement_epoch
            && point.post_generation == entry.generation)
            return &point;
    return nullptr;
}

juce::String chainDetail (const KirinChainPoint& point, bool wide)
{
    const auto compound = juce::String ("   DM ") + measuredText (point.delta_m, true)
        + "  DTP " + measuredText (point.delta_tp, true)
        + "  REL " + measuredText (point.relation, true);
    const auto label = juce::String ("400 ms / CONTENT END ") + juce::String (point.endpoint);
    return wide ? label + "   M400 " + measuredText (point.pre_m) + "/" + measuredText (point.post_m)
            + "   TP400 " + measuredText (point.pre_tp) + "/" + measuredText (point.post_tp)
            + compound
        : label + compound;
}

#include "HyphaCaptureHistoryLine.h"

void paintClipPips (juce::Graphics& g,
                    juce::Rectangle<float> plot,
                    const std::vector<KirinMeterHistoryEntry>& history,
                    const time_history::HistoryAxis& axis,
                    double sampleRate,
                    const KirinMeterSession* meter)
{
    const std::array<juce::Colour, 6> clipColours {
        COL_LED_BLUE, COL_SPECTRUM_POST, COL_FLORA_BR, COL_GUIDE_BR, COL_NORMAL, COL_FLORA
    };
    for (std::size_t index = 0; index < history.size(); ++index)
        for (std::size_t channel = 0; channel < channel_clip::count (meter); ++channel)
            if (history[index].clip_event_count[channel] > 0u)
            {
                const auto x = plot.getX()
                             + static_cast<float> (normalizedHistoryX (
                                   history, axis, history[index], index, sampleRate))
                               * plot.getWidth();
                const auto y = plot.getBottom() - 2.0f
                             - static_cast<float> (channel) * 4.0f;
                const auto colour = clipColours[channel % clipColours.size()];
                g.setColour (colour.withAlpha (0.24f));
                g.fillEllipse (x - 3.0f, y - 1.0f, 6.0f, 4.0f);
                g.setColour (colour.withAlpha (0.94f));
                g.fillRoundedRectangle (x - 1.5f, y, 3.0f, 2.0f, 1.0f);
            }
}

void paintHover (juce::Graphics& g,
                 const Layout& layout,
                 juce::Rectangle<float> loudnessPlot,
                 const std::vector<KirinMeterHistoryEntry>& history,
                 const time_history::HistoryAxis& axis,
                 std::optional<std::size_t> hoveredIndex,
                 LoudnessAxis scale,
                 bool chainBand,
                 double sampleRate)
{
    if (! hoveredIndex.has_value() || *hoveredIndex >= history.size())
        return;
    const auto index = *hoveredIndex;
    const auto& entry = history[index];
    const auto x = layout.sharedPlot.getX()
                 + static_cast<float> (normalizedHistoryX (
                       history, axis, entry, index, sampleRate)) * layout.sharedPlot.getWidth();
    g.setColour (COL_LED_BLUE.withAlpha (0.34f));
    g.drawVerticalLine (juce::roundToInt (x), layout.sharedPlot.getY(),
                        layout.sharedPlot.getBottom());
    if (std::isfinite (entry.lufs_m.mean))
    {
        const auto y = yForLoudness (loudnessPlot, entry.lufs_m.mean, scale);
        g.setColour (COL_SPECTRUM_POST);
        g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
    }
    // The TP axis covers only -1..+3 dBTP, where events live; a lower TP has no place on it.
    if (! scale.delta && std::isfinite (entry.true_peak.max) && entry.true_peak.max > -1.0)
    {
        const auto y = chainBand ? layout.sharedPlot.getBottom() - 4.5f
                                 : true_peak::markY (layout.sharedPlot);
        g.setColour (COL_TRUE_PEAK_BR);
        g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
    }
}
}

#include "HyphaCaptureHistoryHitTest.h"

void paint (juce::Graphics& g,
            juce::Rectangle<int> area,
            const std::vector<KirinMeterHistoryEntry>& history,
            bool delta,
            double sampleRate,
            presentation::Context presentation,
            std::optional<std::size_t> hoveredIndex,
            juce::String contextFact,
            const KirinMeterSession* meter,
            const KirinChainSnapshot* chain,
            const std::vector<KirinChainPoint>* chainPoints,
            chain_action::GeometryCache* chainCache,
            const KirinChainPoint* selectedChain,
            bool suppressLiveValue,
            int headerExtra,
            bool stopped)
{
    surface_material::paintPanel (g, area.toFloat(), 0.62f);
    main_frame::paint (g, area.toFloat()); // Keep LEVEL's recessed shadow above its glass fill.
    const auto layout = layoutFor (area, headerExtra);
    const auto peakSummary = delta ? TruePeakSummary {} : analyseTruePeak (history, sampleRate);

    const auto axis = levelAxis (history, delta ? meter : nullptr);
    if (delta && hoveredIndex && *hoveredIndex < history.size()
        && ! inWindow (axis, history[*hoveredIndex], sampleRate))
        hoveredIndex.reset();
    const auto chainView = chain_action::View { chain, chainPoints, axis.lastObserved };
    const auto bandHeight = chainView.visible() ? chainBandHeight (layout) : 0.0f;
    const bool showsBand = bandHeight > 0.0f;
    const bool holding = contextFact == "HOLD";
    constexpr auto maximumPrefix = "MAX M ";
    HeaderFacts facts;
    facts.delta = delta;
    facts.chain = showsBand;
    if (contextFact.startsWith (maximumPrefix))
        facts.maximumMomentary = display_number::withMinus (contextFact.fromFirstOccurrenceOf (maximumPrefix, false, false)
                                                                .upToFirstOccurrenceOf (" LUFS", false, false));
    else if (! holding)
        facts.status = contextFact;
    if (peakSummary.available && ! peakSummary.eventIndices.empty())
    {
        facts.maximumPeak = display_number::withMinus (history_inspection::peakText (peakSummary.windowMaximumDbtp));
        const auto secondUnit = i18n::tr ("sec"); // 訳がある言語だけ単位の語を替える。
        facts.peakTime = relativeTimeText (peakSummary.secondsBeforeEnd);
        if ((stopped || holding) && facts.peakTime == "NOW") facts.peakTime = "LAST";
        if (secondUnit != "sec") facts.peakTime = facts.peakTime.replace (" s", " " + secondUnit);
    }
    juce::String detail;
    if (hoveredIndex.has_value() && *hoveredIndex < history.size())
    {
        const auto& entry = history[*hoveredIndex];
        detail = history_inspection::positionText (entry, sampleRate)
               + (entry.observation_count > 1u ? juce::String ("   M / ") + hypha::i18n::tr (delta ? "Interval average" : "Energy average") + " " : juce::String ("   M "))
               + measuredText (entry.lufs_m.mean, delta);
        if (! delta)
            detail += "   TP " + history_inspection::peakText (entry.true_peak.max) + " dBTP";
        if (! delta && channel_clip::total (entry.clip_event_count, meter) > 0u)
            detail += "   " + channel_clip::text (entry.clip_event_count, meter, true);
        if (! delta && showsBand)
            if (const auto* point = chainAtExactEndpoint (chainView, entry))
                detail = chainDetail (*point, layout.legend.getWidth() >= 700);
    }
    else if (selectedChain != nullptr && showsBand)
        detail = chainDetail (*selectedChain, layout.legend.getWidth() >= 700);
    if (holding)
        detail = detail.isEmpty() ? contextFact : contextFact + "   |   " + detail;
    paintHeader (g, headerFor (area, headerExtra).words, facts, presentation);

    if (history.empty())
    {
        g.setColour (COL_MUTED);
        g.setFont (monoFont (presentation, typography::TextRole::status,
                             typography::Composition::visualization));
        const auto plotText = layout.sharedPlot.toNearestInt();
        if (presentation.output == presentation::OutputTarget::capture)
            text_style::drawText (g, juce::String ("HISTORY ") + emDash(), plotText,
                                  juce::Justification::centred);
        else if (! delta && contextFact.isEmpty())
            play_first::level (g, plotText, presentation);
        else
        {
            const juce::String reason ("No measured history yet");
            const juce::String next (delta ? "Play PRE + POST" : "Play audio"); // 差分と保持中
            const auto font = g.getCurrentFont();
            const auto rowHeight = juce::roundToInt (std::ceil (font.getHeight())) + 4;
            // The empty state never promises playback will fill a held/other context.
            const bool room = contextFact.isEmpty() && plotText.getHeight() >= rowHeight * 2
                && text_style::shownWidth (font, reason) <= plotText.getWidth()
                && text_style::shownWidth (font, next) <= plotText.getWidth();
            auto label = room ? plotText.withSizeKeepingCentre (plotText.getWidth(), rowHeight * 2) : plotText;
            text_style::drawText (g, reason, room ? label.removeFromTop (rowHeight) : label,
                                  juce::Justification::centred);
            if (room) text_style::drawText (g, next, label, juce::Justification::centred);
        }
        return;
    }

    const auto loudnessPlot = layout.sharedPlot.withBottom (
        layout.sharedPlot.getBottom() - bandHeight);
    const auto band = layout.sharedPlot.withTop (loudnessPlot.getBottom());
    const auto scale = axisForHistory (history, delta);
    std::vector<double> absoluteTicks;
    for (auto tick = scale.top; tick >= scale.bottom - 0.5; tick -= 6.0) absoluteTicks.push_back (tick);
    const std::array<double, 5> deltaTicks { scale.top, scale.top / 2.0, 0.0, scale.bottom / 2.0, scale.bottom };
    g.setFont (monoFont (presentation, typography::TextRole::historyAxis,
                         typography::Composition::visualization));
    const auto paintLoudnessTicks = [&] (const auto& ticks)
    {
        std::vector<float> centres;
        for (const auto tick : ticks) centres.push_back (yForLoudness (loudnessPlot, tick, scale));
        // A short plot names the ends and the middle; numbers that would overlap thin out further.
        const auto named = axis_labels::named (centres, axis_labels::endsFirst (ticks.size()), 15.0f);
        for (size_t index = 0; index < ticks.size(); ++index)
        {
            if (loudnessPlot.getHeight() < 110.0f
                && index != 0 && index != ticks.size() / 2 && index != ticks.size() - 1
                && ! (! delta && scale.top > 0.0 && ticks[index] == 0.0))
                continue;
            const auto tick = ticks[index];
            const auto y = juce::roundToInt (yForLoudness (loudnessPlot, tick, scale));
            const bool zero = (delta || scale.top > 0.0) && tick == 0.0; // 0 より上がある時も 0 の線は目立たせる。
            g.setColour ((zero ? COL_FLORA_BR : COL_MUTED).withAlpha (
                zero ? 0.42f : 0.25f));
            g.drawHorizontalLine (y, loudnessPlot.getX(), loudnessPlot.getRight());
            if (! named[index]) continue;
            g.setColour (COL_TEXT_TERTIARY);
            const auto label = (delta && tick > 0.0 ? "+" : "")
                             + hypha::display_number::fixedAscii (tick, 0);
            text_style::drawText (g, label, layout.loudnessLabels.getX(), y - 7,
                        layout.loudnessLabels.getWidth() - 3, 14,
                        juce::Justification::centredRight);
        }
    };
    if (delta)
        paintLoudnessTicks (deltaTicks);
    else
        paintLoudnessTicks (absoluteTicks);
    const bool currentDelta = ! suppressLiveValue && ! stopped && ! holding
        && isNow (axis, history.back(), sampleRate)
        && std::isfinite (history.back().lufs_m.mean);
    paintPath (g, loudnessPlot, history, axis, scale,
               COL_SPECTRUM_POST, 0.96f, 2.0f, sampleRate, ! delta || currentDelta);
    if (! delta)
    {
        if (showsBand)
        {
            chain_action::GeometryCache temporary;
            auto& geometry = chainCache == nullptr ? temporary : *chainCache;
            geometry.update (band, chainView);
            geometry.paint (g);
            g.setColour (COL_MUTED.brighter (0.25f));
            g.setFont (monoFont (presentation, typography::TextRole::historyAxis,
                                 typography::Composition::visualization));
            text_style::drawText (g, "REL", layout.loudnessLabels.getX(), juce::roundToInt (band.getY()),
                        layout.loudnessLabels.getWidth() - 2, 12,
                        juce::Justification::centredRight);
            text_style::drawText (g, "PRE", layout.loudnessLabels.getX(), juce::roundToInt (band.getBottom() - 14.0f),
                        layout.loudnessLabels.getWidth() - 2, 7,
                        juce::Justification::centredRight);
            text_style::drawText (g, "POST", layout.loudnessLabels.getX(), juce::roundToInt (band.getBottom() - 8.0f),
                        layout.loudnessLabels.getWidth() - 2, 7,
                        juce::Justification::centredRight);
        }
        else
            true_peak::paintEvents (g, layout.sharedPlot, history, axis, peakSummary, sampleRate);
        paintClipPips (g, loudnessPlot, history, axis, sampleRate, meter);
        paintNoInput (g, loudnessPlot, history, presentation);
    }
    if (! delta || currentDelta)
        paintCurrentLoudness (g, loudnessPlot, history, scale,
                              holding, stopped, suppressLiveValue, presentation);
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (monoFont (presentation, typography::TextRole::historyAxis,
                         typography::Composition::visualization));
    text_style::drawText (g, display_number::withMinus (i18n::tr ("-60 s")),
                          layout.timeLabels.withWidth (56), juce::Justification::centredLeft);
    text_style::drawText (g, "-30", layout.timeLabels.withSizeKeepingCentre (30, layout.timeLabels.getHeight()),
                juce::Justification::centred);
    const bool frozen = stopped || holding;
    const int endWidth = frozen ? 48 : 24; // 300% の字でも LAST が欠けない幅。
    text_style::drawText (g, frozen ? "LAST" : "NOW", layout.timeLabels.withLeft (layout.timeLabels.getRight() - endWidth),
                juce::Justification::centredRight);
    paintHover (g, layout, loudnessPlot, history, axis, hoveredIndex, scale, showsBand,
                sampleRate);
    paintDetail (g, layout.sharedPlot, detail, presentation);
    if (selectedChain != nullptr && showsBand)
        if (const auto x = chain_action::xFor (layout.sharedPlot, chainView, *selectedChain))
        {
            g.setColour (COL_LED_BLUE.withAlpha (0.48f));
            g.drawVerticalLine (juce::roundToInt (*x), band.getY(), band.getBottom());
        }
}
}
