#include "HyphaDisplayNumber.h"
#include "HyphaTimeSnapshotPainter.h"
#include "HyphaLanguage.h"
#include "HyphaMonotoneCurve.h"
#include "HyphaCaptureHistoryTruePeak.h"
#include "HyphaPlayFirstHint.h"

#include "HyphaLevelMetricContract.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

#include <array>
#include <limits>
#include <tuple>
#include <cmath>
#include "HyphaDisplayDecimal.h"

namespace hypha::time_snapshot
{
namespace
{
constexpr auto visualization = typography::Composition::visualization;

int lineHeight (presentation::Context context, typography::TextRole role)
{
    return text_style::requiredLineHeight (typography::resolve (context, role, visualization), 0);
}

juce::String number (double value, int places, bool signedValue)
{
    if (! std::isfinite (value)) return "---";
    // Keep the number font fixed and normalize zero at the displayed precision.
    const auto rounded = display_decimal::rounded (value, places);
    const auto text = juce::String (std::abs (rounded), places);
    return (rounded < 0.0 ? juce::String::fromUTF8 ("−")
                               : signedValue ? juce::String ("+") : juce::String()) + text;
}

float xFor (const Presentation& presentation, juce::Rectangle<float> plot, std::uint64_t cutoff)
{
    return plot.getX() + static_cast<float> (presentation.normalizedX (cutoff)) * plot.getWidth();
}

// 縦の目盛の両端。
struct Span { double low = -36.0, high = 0.0; };

float yFor (juce::Rectangle<float> plot, Span span, double value)
{
    return plot.getBottom() - static_cast<float> (juce::jlimit (0.0, 1.0,
        (value - span.low) / (span.high - span.low))) * plot.getHeight();
}

#include "HyphaTimeSnapshotTraces.h"

// 上の段: 出ている最大の少し上から 24〜30 dB 分（LEVEL の図と同じ決まり。6 dB の段が替わる時だけ動く）。
// PSR の段: 差は ±3 dB に収まれば ±3、超えれば −9〜+3。
Span spanFor (const Presentation& presentation, const Component& component, bool psr, meter_context::ScaleMode scale)
{
    const bool delta = component.facts.current.target == KIRIN_TIME_DELTA;
    double highest = -200.0, lowest = 200.0;
    const auto take = [&] (Metric metric) {
        const auto index = rangeIndex (metric);
        for (const auto& entry : component.history)
        {
            const auto value = entry.ranges[index].mean;
            if (entry.valid_count[index] == 0u || ! std::isfinite (value) || (! delta && value <= -70.0)) continue;
            highest = std::max (highest, value);
            lowest = std::min (lowest, value);
        }
    };
    if (psr)
    {
        if (! delta) return { 4.0, 16.0 };
        take (Metric::psr);
        return highest <= 3.0 && lowest >= -3.0 ? Span { -3.0, 3.0 } : Span { -9.0, 3.0 };
    }
    if (delta)
    {
        double reach = 12.0; // 描く線（M・S・True Peak）のどれも端に張り付けない
        for (const auto index : { rangeIndex (Metric::momentary), rangeIndex (Metric::shortTerm) })
        {
            capture_history::DeltaReach line;
            for (const auto& entry : component.history) if (entry.valid_count[index] != 0u) line.take (entry.ranges[index].mean);
            reach = std::max (reach, line.value());
        }
        capture_history::DeltaReach peak;
        for (const auto value : peaks3s (presentation, component)) peak.take (value);
        reach = std::max (reach, peak.value());
        return { -reach, reach };
    }
    take (Metric::momentary);
    take (Metric::shortTerm);
    if (highest <= -200.0) return { meter_context::loudnessFloor (scale), 0.0 };
    // 下の端は音量の線で決め、上の端は True Peak と上限の線も入るところまで上げる。
    const auto loudTop = juce::jlimit (-18.0, 0.0, std::ceil ((highest + 2.0) / 6.0) * 6.0);
    const auto bottom = loudTop - (lowest < loudTop - 24.0 ? 30.0 : 24.0);
    double peak = -200.0;
    for (const auto value : peaks3s (presentation, component))
        if (std::isfinite (value)) peak = std::max (peak, value);
    return { bottom, peak > -200.0 ? juce::jlimit (loudTop, 12.0, juce::jmax (loudTop, std::ceil ((peak + 1.0) / 6.0) * 6.0))
                                   : loudTop };
}

// 一番小さい画面は線の上に単位を置けないので、上の端の目盛に添える。
int axisGutter (presentation::Context context)
{
    const auto font = monoFont (context, typography::TextRole::axis, visualization);
    const auto widest = context.density == observatory::Density::compact ? u8"−24 LUFS" : u8"−72";
    return juce::roundToInt (std::ceil (text_style::shownWidth (font, juce::String::fromUTF8 (widest)))) + 2;
}

void axes (juce::Graphics& g, juce::Rectangle<float> plot, Span span, bool delta,
           presentation::Context context, const char* unit, juce::Colour inkLeft = COL_TEXT_TERTIARY,
           const char* rightUnit = nullptr)
{
    g.setFont (monoFont (context, typography::TextRole::axis, visualization));
    const auto line = lineHeight (context, typography::TextRole::axis);
    const auto labelWidth = axisGutter (context) - 2;
    const bool compact = context.density == observatory::Density::compact;
    for (unsigned tick = 0; tick < 3u; ++tick)
    {
        const auto value = span.high - (span.high - span.low) * tick / 2.0;
        const auto y = yFor (plot, span, value);
        g.setColour (COL_MUTED.withAlpha (tick == 1u ? 0.20f : 0.28f));
        g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
        if (tick == 1u || (tick == 2u && plot.getHeight() < 2 * line)) continue;
        const auto text = number (value, 0, delta && value != 0.0);
        const auto top = tick == 0u ? juce::roundToInt (plot.getY()) : juce::roundToInt (plot.getBottom()) - line;
        g.setColour (inkLeft);
        text_style::drawText (g, text + (compact && tick == 0u ? " " + juce::String (unit) : juce::String()),
            juce::Rectangle<int> (juce::roundToInt (plot.getX()) - labelWidth - 2, top, labelWidth, line),
            juce::Justification::centredRight, false);
        if (rightUnit == nullptr) continue;
        // 右の目盛は True Peak の線の色。左（ラウドネス）と同じ高さで、量と単位を分ける。
        g.setColour (truePeakInk.withAlpha (0.82f));
        text_style::drawText (g, text + (compact && tick == 0u ? " " + juce::String (rightUnit) : juce::String()),
            juce::Rectangle<int> (juce::roundToInt (plot.getRight()) + 2, top, labelWidth, line),
            juce::Justification::centredLeft, false);
    }
}

// 目盛の単位は図ごとに 1 か所。下の端に置く（上の端は、仕上げた曲の True Peak の線がいつも通る）。
void unitLabel (juce::Graphics& g, juce::Rectangle<float> plot, const char* unit, presentation::Context context,
                juce::Colour inkLeft = COL_TEXT_TERTIARY, const char* rightUnit = nullptr)
{
    const auto line = lineHeight (context, typography::TextRole::axis);
    if (context.density == observatory::Density::compact || plot.getHeight() < 2.0f * line) return;
    g.setFont (monoFont (context, typography::TextRole::axis, visualization));
    const auto room = plot.withTop (plot.getBottom() - float (line)).reduced (5.0f, 0.0f).toNearestInt();
    g.setColour (inkLeft);
    text_style::drawText (g, unit, room, juce::Justification::centredLeft);
    if (rightUnit == nullptr) return;
    g.setColour (truePeakInk.withAlpha (0.82f));
    text_style::drawText (g, rightUnit, room, juce::Justification::centredRight);
}

// 再生していない間の空白には、短い字を 1 つ置く（線が切れた理由が分かるように）。
void stopGaps (juce::Graphics& g, const Presentation& presentation, const Component& component,
               juce::Rectangle<float> plot, presentation::Context context)
{
    const auto rate = presentation.packet().post_span.sample_rate;
    const auto words = i18n::tr ("No playback");
    const auto font = monoFont (context, typography::TextRole::axis, visualization);
    const auto line = lineHeight (context, typography::TextRole::axis);
    g.setFont (labelFont (font, font.getHeight()));
    g.setColour (COL_TEXT_TERTIARY);
    const KirinTimeHistoryEntryV2* previous = nullptr;
    for (const auto& entry : component.history)
    {
        if (previous != nullptr && entry.run != previous->run && previous->first_observed >= presentation.packet().range_start
            && entry.first_observed > previous->last_observed + rate / 2u)
        {
            const auto from = xFor (presentation, plot, previous->last_observed);
            const auto to = xFor (presentation, plot, entry.first_observed);
            // 横に入らない字（英語の 2 語）は 2 行に分ける。
            const auto parts = juce::StringArray::fromTokens (words, " ", {});
            const bool fits = to - from >= text_style::shownWidth (font, words) + 6.0f;
            int rows = fits ? 1 : parts.size();
            for (const auto& part : parts)
                if (! fits && to - from < text_style::shownWidth (font, part) + 4.0f) rows = 0;
            if (rows > 0 && plot.getHeight() >= float (line * rows))
                for (int row = 0; row < rows; ++row)
                    text_style::drawText (g, fits ? words : parts[row],
                        juce::Rectangle<float> (from, plot.getCentreY() - line * rows * 0.5f + float (line * row),
                                                to - from, float (line)).toNearestInt(), juce::Justification::centred);
        }
        previous = &entry;
    }
}

void timeline (juce::Graphics& g, juce::Rectangle<int> area, const Presentation& presentation,
               const Component& component, presentation::Context context)
{
    g.setFont (monoFont (context, typography::TextRole::axis, visualization));
    g.setColour (COL_TEXT_TERTIARY);
    const auto rate = presentation.packet().post_span.sample_rate;
    if (rate == 0u) return;
    const auto seconds = [&] (std::uint64_t frames)
    { return hypha::display_number::fixedAscii (static_cast<double> (frames) / rate, 1) + " s"; };
    auto left = area.removeFromLeft (area.getWidth() / 2);
    text_style::drawText (g, seconds (presentation.packet().range_start), left,
                          juce::Justification::centredLeft);
    // 止まっている等の理由の字が出ている時は、そちらが 1 か所で言う（下の端には重ねない）。
    const auto text = seconds (presentation.packet().local_cutoff)
        + (component.facts.history_hold != 0u && currentReason (component).isEmpty() ? " HOLD" : "");
    text_style::drawText (g, text, area, juce::Justification::centredRight);
}
}

Geometry geometry (juce::Rectangle<int> area, presentation::Context context, bool showPsr)
{
    Geometry result;
    auto remaining = area.reduced (6, 2);
    const auto legendHeight = lineHeight (context, typography::TextRole::legend);
    const auto statusHeight = lineHeight (context, typography::TextRole::axis);
    const auto axisHeight = lineHeight (context, typography::TextRole::axis);
    result.mainReadout = remaining.removeFromTop (juce::jmax (legendHeight,
        lineHeight (context, typography::TextRole::primaryValue)));
    const bool full = context.density == observatory::Density::observatory
                   || context.density == observatory::Density::inspection;
    if (full || ! showPsr) result.mainStatus = remaining.removeFromTop (statusHeight);
    result.mainAxis = remaining.removeFromBottom (axisHeight);
    if (showPsr)
    {
        const auto rowHeight = lineHeight (context, psrReadoutRole);
        // 主役は上の段。PSR の段は残りの 3 割。
        // 一番小さい画面は理由を値の行の右に置き、目盛の数字が 2 つ入る高さを残す。
        const bool compact = context.density == observatory::Density::compact;
        const auto statusRow = compact ? 0 : statusHeight;
        auto plotSpace = juce::jmax (0, (remaining.getHeight() - rowHeight - statusRow - 4) * 3 / 10);
        if (compact) plotSpace = juce::jmax (plotSpace, 2 * statusHeight);
        auto psr = remaining.removeFromBottom (rowHeight + statusRow + plotSpace);
        result.psrReadout = psr.removeFromTop (rowHeight);
        result.psrHelp = result.psrReadout.removeFromRight (rowHeight);
        result.psrStatus = compact ? result.psrReadout.removeFromRight (result.psrReadout.getWidth() * 11 / 20)
                                   : psr.removeFromTop (statusHeight);
        result.psrPlot = psr.toFloat();
        remaining.removeFromBottom (4);
    }
    result.mainPlot = remaining.toFloat();
    const auto inset = static_cast<float> (axisGutter (context));
    result.mainPlot.reduce (inset, 0.0f);
    result.psrPlot.reduce (inset, 0.0f);
    return result;
}

juce::String targetText (std::uint8_t target)
{
    return target == KIRIN_TIME_DELTA ? juce::String::fromUTF8 ("Δ")
         : target == KIRIN_TIME_PRE ? "PRE" : "POST";
}

juce::String currentText (const Component& component, Metric metric, bool includeTarget)
{
    const bool delta = component.facts.current.target == KIRIN_TIME_DELTA;
    const auto text = number (component.value (metric), metric == Metric::correlation ? 2 : 1,
                              delta || metric == Metric::correlation);
    return (includeTarget ? targetText (component.facts.current.target) + " " : juce::String()) + text;
}
juce::String currentReason (const Component& component)
{
    if (component.facts.current.state == KIRIN_TIME_CURRENT_WAITING
        || component.facts.current.state == KIRIN_TIME_CURRENT_MISSING)
    {
        switch (component.facts.reason)
        {
            case KIRIN_TIME_REASON_WAITING: return "Waiting for corresponding PRE observation";
            case KIRIN_TIME_REASON_STOPPED: return "PRE observation stopped; history held";
            case KIRIN_TIME_REASON_INCOMPATIBLE: return "PRE and POST observations are incompatible";
            case KIRIN_TIME_REASON_MISSING: return "No PRE data. Check PRE";
            case KIRIN_TIME_REASON_CLOCK_UNVERIFIED: return clockUnverifiedText (component.hostCycle);
            default: break;
        }
    }
    switch (component.facts.current.state)
    {
        case KIRIN_TIME_CURRENT_LIVE: return {};
        case KIRIN_TIME_CURRENT_WAITING: return "Waiting for corresponding observation";
        case KIRIN_TIME_CURRENT_STOPPED: return "Stopped; history held";
        case KIRIN_TIME_CURRENT_EXPIRED: return "No new readings; history kept";
        default: return "Reading unavailable";
    }
}

namespace
{
// 2 段目（PSR）は値がある時だけ。今の値か、線に引ける点が 1 つでもあれば出す。
bool psrLaneShown (const Presentation& presentation)
{
    if (! presentation.psrVisible()) return false;
    const auto& psr = presentation.psr();
    if (psr.currentAvailable (Metric::psr)) return true;
    const auto index = rangeIndex (Metric::psr);
    for (const auto& entry : psr.history)
        if (entry.valid_count[index] != 0u && std::isfinite (entry.ranges[index].mean)) return true;
    return false;
}

// 止まっていて、主の 3 つの値がまだ 1 度も無い（開き直した直後・組を替えた直後）。
bool nothingToHold (const Component& component)
{
    if (component.facts.current.state != KIRIN_TIME_CURRENT_STOPPED) return false;
    for (const auto metric : { Metric::shortTerm, Metric::momentary, Metric::truePeak })
        for (const auto& entry : component.history)
            if (entry.valid_count[rangeIndex (metric)] != 0u) return false;
    return true;
}

juce::String mainReadingReason (const Component& component, bool showMomentary)
{
    const auto reason = currentReason (component);
    if (reason.isNotEmpty()) return reason;
    const bool noMomentary = showMomentary && ! component.currentAvailable (Metric::momentary);
    const bool noShortTerm = ! component.currentAvailable (Metric::shortTerm), noPeak = ! component.currentAvailable (Metric::truePeak);
    if (noShortTerm && ! noPeak) return "LUFS-S shows after 3 s of play"; // the meter's window, true whatever the cause
    if (noMomentary || noPeak) return "Reading unavailable"; // absence alone does not establish a cause
    return {};
}
}

juce::String helpAt (juce::Rectangle<int> area, const Presentation& presentation,
                     presentation::Context context, juce::Point<int> point)
{
    const auto layout = geometry (area, context, psrLaneShown (presentation));
    if (layout.psrHelp.contains (point) || layout.psrReadout.contains (point))
    {
        auto help = text_style::shownText ("PSR is the highest True Peak minus LUFS-S, both over the same 3 seconds. "
            "PSR independently compares POST minus PRE when the same moment is verified; "
            "otherwise it shows the local PRE or POST observation. Waiting never substitutes POST.");
        auto reason = currentReason (presentation.psr());
        if (reason.isEmpty() && ! presentation.psr().currentAvailable (Metric::psr))
            reason = "PSR unavailable for this reading";
        if (reason.isNotEmpty()) help += "\n" + text_style::shownText (reason);
        return help;
    }
    if (layout.psrPlot.contains (point.toFloat()))
        return "PSR history stops at its verified cutoff. Gaps and different runs are not connected.";
    if ((layout.mainReadout.contains (point) || layout.mainPlot.contains (point.toFloat()))
        && presentation.main().facts.current.target == KIRIN_TIME_DELTA
        && presentation.main().facts.reason == KIRIN_TIME_REASON_INCOMPATIBLE)
        return "Check PRE and POST formats. Play continuously for 0.4 s for M and TP, or 3 s for S";
    // 上限を超えた所に触ると、その区間の時刻と最大、この窓で超えた回数を出す。
    if (presentation.main().facts.current.target != KIRIN_TIME_DELTA
        && layout.mainPlot.contains (point.toFloat()))
    {
        const auto spans = overSpans (presentation, presentation.main());
        const auto& packet = presentation.packet();
        const auto seconds = [&] (std::uint64_t at) {
            return number (double (at - packet.range_start) / packet.post_span.sample_rate, 1, false); };
        for (const auto& span : spans)
            if (point.x >= xFor (presentation, layout.mainPlot, span.first) - 5.0f
                && point.x <= xFor (presentation, layout.mainPlot, span.last) + 5.0f)
                return seconds (span.first) + (span.first == span.last ? juce::String()
                        : juce::String::fromUTF8 (u8"–") + seconds (span.last))
                    + " s  TP " + number (span.maximum, 1, false) + " dBTP\n"
                    + text_style::shownText ("Times True Peak went over the limit in this window: ")
                    + juce::String (int (spans.size()));
    }
    if (layout.mainReadout.contains (point) || layout.mainPlot.contains (point.toFloat()))
        return "The TRUE PEAK line is the highest value in the last 3 seconds. POST history goes on while PSR waits for its comparison.";
    return {};
}

void paint (juce::Graphics& g, juce::Rectangle<int> area, const Presentation& presentation,
            meter_context::ScaleMode scale, presentation::Context context,
            const juce::String& rangeLabel)
{
    surface_material::paintPanel (g, area.toFloat(), 0.84f);
    main_frame::paint (g, area.toFloat());
    const bool psrShown = psrLaneShown (presentation);
    const auto layout = geometry (area, context, psrShown);
    const auto& main = presentation.main();
    const auto& psr = presentation.psr();
    const bool mainDelta = main.facts.current.target == KIRIN_TIME_DELTA;
    const bool compact = context.density == observatory::Density::compact;
    const bool held = main.facts.history_hold && main.facts.current.state == KIRIN_TIME_CURRENT_STOPPED;
    // 一番小さい画面は止まっていても S と TP の 2 つ（3 つ置くと TP の字が欠ける）。
    const bool showMomentary = ! compact;
    g.setFont (monoFont (context, typography::TextRole::legend, visualization));
    auto legend = layout.mainReadout;
    // 窓の長さは下の端の時刻が示すので、ここには置かない。
    juce::ignoreUnused (rangeLabel);
    // 主役は S。S を先頭に大きく出し、M と TP は同じ行に今の大きさで添える。
    const std::array<Metric, 3> metrics { Metric::shortTerm, Metric::momentary, Metric::truePeak };
    const std::array<const char*, 3> names { compact ? "S" : "LUFS-S", compact ? "M" : "LUFS-M",
                                             compact ? "TP" : "TRUE PEAK" };
    const auto ink = inkFor (main.facts.current.target);
    const std::array<juce::Colour, 3> colours { ink, ink.withAlpha (0.62f), truePeakInk };
    const std::array<float, 3> samples { compact ? 2.0f : 2.4f, 1.0f, 1.5f };
    // 差の時と一番小さい画面は、名だけでは単位が分からないので値に添える。
    const std::array<const char*, 3> units { mainDelta ? "LU" : "LUFS", mainDelta ? "LU" : "LUFS",
                                             mainDelta ? "dB" : "dBTP" };
    const bool showUnit = compact || mainDelta;
    const auto plain = g.getCurrentFont();
    const auto hero = monoFont (context, typography::TextRole::primaryValue, visualization);
    const auto style = typography::resolve (context, typography::TextRole::legend, visualization);
    const auto gap = juce::roundToInt (plain.getHeight() * 1.2f);
    // 値の無い札は出さない（PLR・CORR は LEVEL と SPACE が出す）。
    for (unsigned index = 0; index < 3u; ++index)
    {
        if (index == 1u && ! showMomentary) continue;
        const auto value = metrics[index] == Metric::truePeak ? number (peak3sNow (presentation, main, held), 1, mainDelta)
                         : held ? number (presentation.heldMainValue (metrics[index]), 1, mainDelta)
                                : currentText (main, metrics[index]);
        if (value == "---") continue;
        g.setColour (colours[index].withMultipliedAlpha (held ? 0.8f : 1.0f));
        if (samples[index] > 0.0f)
        {
            const auto mark = legend.removeFromLeft (juce::jmin (18, legend.getWidth())).toFloat();
            g.fillRect (mark.getX(), mark.getCentreY() - samples[index] * 0.5f, 13.0f, samples[index]);
        }
        const bool big = index == 0u;
        const auto unit = showUnit || metrics[index] == Metric::truePeak
            ? " " + juce::String (units[index]) : juce::String();
        const auto name = juce::String (names[index]) + (big ? juce::String() : " " + value + unit);
        g.setFont (labelFont (plain, plain.getHeight()));
        const auto width = text_style::requiredWidth (plain, name, style) + (big ? 6 : gap);
        text_style::drawText (g, name, legend.removeFromLeft (juce::jmin (width, legend.getWidth())),
                              juce::Justification::centredLeft);
        if (! big) continue;
        g.setFont (labelFont (hero, hero.getHeight()));
        const auto wide = juce::roundToInt (std::ceil (text_style::shownWidth (hero, value))) + gap;
        text_style::drawText (g, value, legend.removeFromLeft (juce::jmin (wide - (showUnit ? gap : 0), legend.getWidth())),
                              juce::Justification::centredLeft);
        if (! showUnit) continue;
        g.setFont (labelFont (plain, plain.getHeight()));
        legend.removeFromLeft (juce::jmin (4, legend.getWidth()));
        const auto after = text_style::requiredWidth (plain, unit, style) + gap;
        text_style::drawText (g, unit.trimStart(), legend.removeFromLeft (juce::jmin (after, legend.getWidth())),
                              juce::Justification::centredLeft);
    }
    g.setFont (monoFont (context, typography::TextRole::axis, visualization));
    g.setColour (COL_TEXT_SECONDARY);
    // まだ一度も測っていない時は、中央の案内 1 か所だけにする。
    const bool firstPlay = nothingToHold (main) || (! mainDelta && main.history.empty()
        && main.facts.current.state == KIRIN_TIME_CURRENT_WAITING);
    const auto mainReason = firstPlay ? juce::String() : mainReadingReason (main, showMomentary);
    text_style::drawText (g, mainReason, layout.mainStatus, juce::Justification::centredLeft);
    const auto mainSpan = spanFor (presentation, main, false, scale);
    const auto axisInk = ink.withAlpha (0.82f);
    const char* peakUnit = mainDelta ? "dB" : "dBTP";
    axes (g, layout.mainPlot, mainSpan, mainDelta, context, mainDelta ? "LU" : "LUFS", axisInk, peakUnit);
    mainTraces (g, presentation, main, layout.mainPlot, showMomentary, mainSpan, compact);
    if (! mainDelta && ! main.history.empty())
    {   // 超えの三角が乗る線の値（−1 dBTP）を右の目盛に書く。上下の目盛に触れる時は書かない。
        const auto line = lineHeight (context, typography::TextRole::axis);
        const auto limit = yFor (layout.mainPlot, mainSpan, capture_history::true_peak::axisBottom);
        if (limit - line * 0.5f >= layout.mainPlot.getY() + line && limit + line * 0.5f <= layout.mainPlot.getBottom() - line)
        {
            g.setFont (monoFont (context, typography::TextRole::axis, visualization));
            g.setColour (truePeakInk.withAlpha (0.82f));
            text_style::drawText (g, juce::String::fromUTF8 (u8"−1"),
                juce::Rectangle<int> (juce::roundToInt (layout.mainPlot.getRight()) + 2,
                                      juce::roundToInt (limit - line * 0.5f), axisGutter (context) - 2, line),
                juce::Justification::centredLeft, false);
        }
    }
    unitLabel (g, layout.mainPlot, mainDelta ? "LU" : "LUFS", context, axisInk, peakUnit);
    stopGaps (g, presentation, main, layout.mainPlot, context);
    timeline (g, layout.mainAxis, presentation, main, context);
    if (firstPlay)
        play_first::time (g, layout.mainPlot.toNearestInt(), context, mainDelta);
    if (! psrShown) return;
    const bool psrDelta = psr.facts.current.target == KIRIN_TIME_DELTA;
    g.setFont (monoFont (context, psrReadoutRole, visualization));
    g.setColour (COL_TEXT_SECONDARY);
    const auto psrText = psr.currentAvailable (Metric::psr)
        ? "PSR " + currentText (psr, Metric::psr, true) + " dB"
        : "PSR " + targetText (psr.facts.current.target);
    text_style::drawText (g, psrText, layout.psrReadout, juce::Justification::centredLeft, false);
    g.setFont (monoFont (context, typography::TextRole::axis, visualization));
    g.setColour (COL_TEXT_TERTIARY);
    // 止まっている等の理由は 1 回だけ。上の段で言った事は下で繰り返さない。
    const auto reason = currentReason (psr);
    // 1 行を分け合う時は上の段の理由が先。同じ理由は繰り返さない。
    auto statusBox = layout.psrStatus;
    if (compact)
    {
        const auto font = monoFont (context, psrReadoutRole, visualization);
        statusBox = layout.psrReadout.getUnion (layout.psrStatus);
        statusBox.removeFromLeft (juce::roundToInt (std::ceil (text_style::shownWidth (font, psrText))) + 8);
    }
    const auto status = mainReason.isNotEmpty() && layout.mainStatus.isEmpty()
        ? targetText (main.facts.current.target) + ": " + text_style::shownText (mainReason)
        : reason.isNotEmpty() && reason != mainReason ? reason : juce::String();
    text_style::drawText (g, status, statusBox, compact ? juce::Justification::centredRight : juce::Justification::centredLeft);
    const auto psrSpan = spanFor (presentation, psr, true, scale);
    axes (g, layout.psrPlot, psrSpan, psrDelta, context, "dB");
    stroke (g, runsFor (presentation, psr, layout.psrPlot, Metric::psr, psrSpan), layout.psrPlot,
            inkFor (psr.facts.current.target), 2.0f, 0.16f,
            psrDelta ? yFor (layout.psrPlot, psrSpan, 0.0) : layout.psrPlot.getBottom());
    // 単位は右の余白に置く（左上は線に重なる）。一番小さい画面は上の目盛に添えてある。
    if (context.density != observatory::Density::compact)
        text_style::drawText (g, "dB", juce::Rectangle<int> (juce::roundToInt (layout.psrPlot.getRight()) + 2,
                                                             juce::roundToInt (layout.psrPlot.getY()), axisGutter (context) - 2,
                                                             lineHeight (context, typography::TextRole::axis)),
                              juce::Justification::centredLeft, false);
}
}
