#include "HyphaObservatoryView.h"

#include "HyphaCaptureHistoryPainter.h"
#include "HyphaCaptureHistoryGeometry.h"
#include "HyphaChainSummaryText.h"
#include "HyphaChannelReadoutLayout.h"
#include "HyphaLevelConditionFit.h"
#include "HyphaCompactLevelRows.h"
#include "HyphaLevelMetricContract.h"
#include "HyphaLevelValueText.h"
#include "HyphaLanguage.h"
#include "kirin_hypha_display_ffi.h"
#include "HyphaLevelStoppedLra.h"
#include "HyphaBoundedText.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"

#include <array>
#include <cmath>
#include <limits>

namespace hypha::observatory
{
namespace
{
using level_value_text::valueText;
juce::String warmingLra (const KirinObservatoryFrame& frame)
{
    return stopped_lra::stoppedShort (frame) ? juce::String ("Under 60 s")
        : juce::String (stopped_lra::secondsToGo (frame)) + " s left";
}
using level_value_text::levelDeltaDisplayValue;

void paintChainSummary (juce::Graphics& g, juce::Rectangle<int> area,
                        const KirinChainSnapshot& snapshot,
                        const std::vector<KirinChainPoint>& points,
                        presentation::Context context, bool compact)
{
    if (snapshot.count == 0u || points.empty()
        || (snapshot.status != KIRIN_CHAIN_ACTIVE && snapshot.status != KIRIN_CHAIN_HOLD))
        return;
    const auto& point = points.back();
    const auto text = chain_action::summaryText (snapshot, point, compact);
    g.setColour (point.pre_severity == 3u || point.post_severity == 3u
                     ? COL_FLORA_BR : COL_TEXT_SECONDARY);
    g.setFont (monoFont (context, typography::TextRole::status));
    text_style::drawEllipsized (g, text, area.reduced (2, 0),
                               juce::Justification::centredRight);
}

void drawPanel (juce::Graphics& g,
                juce::Rectangle<int> area,
                ExperienceFamily family,
                float opacityOverride = -1.0f)
{
    const auto opacity = opacityOverride >= 0.0f
        ? opacityOverride
        : family == ExperienceFamily::compactMeter ? 0.96f : 0.76f;
    surface_material::paintPanel (g, area.toFloat(), opacity);
}

#include "HyphaObservatoryMetricPanel.h"

double optionValue (double value, bool available)
{
    return available && std::isfinite (value)
        ? value : std::numeric_limits<double>::quiet_NaN();
}
#include "HyphaObservatoryLevelCells.h"
}

void View::paintRecordDisplay (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto family = experienceFamily();
    const auto context = presentationContext();
    const bool hasMeasure = recordDisplay.has_measure != 0u;
    const bool hasSession = recordDisplay.has_session != 0u;
    const bool hasDelta = role == Role::post
        && target() == ObservationTarget::delta
        && recordDisplay.has_delta != 0u
        && recordDisplay.pair_matches_current != 0u
        && recordDisplay.delta.mode == KIRIN_DELTA_MODE_ACTIVE;
    const bool shortTerm = selectedShortTermLoudness;

    const auto& measure = recordDisplay.measure;
    const auto& session = recordDisplay.session;
    const auto& delta = recordDisplay.delta;
    const std::array<juce::String, 6> labels {
        hasDelta ? hypha::delta() + (shortTerm ? "S" : "M") : (shortTerm ? "S" : "M"),
        hasDelta ? hypha::delta() + "PSR" : "PSR",
        "MAX TP", "I",
        hasDelta ? hypha::delta() + "CREST" : "CREST",
        hasDelta ? hypha::delta() + "SHARP" : "SHARP"
    };
    const std::array<double, 6> values {
        hasDelta ? (shortTerm ? delta.lufs_s : delta.lufs)
                 : (shortTerm ? measure.lufs_s : measure.lufs_m),
        hasDelta ? delta.psr : measure.psr,
        session.max_true_peak,
        session.lufs_i,
        hasDelta ? delta.crest : measure.crest,
        hasDelta ? delta.sharpness : measure.sharpness
    };
    const std::array<bool, 6> available {
        hasDelta || hasMeasure,
        hasDelta || hasMeasure,
        hasSession,
        hasSession,
        hasDelta || hasMeasure,
        hasDelta || hasMeasure
    };
    const std::array<const char*, 6> units {
        hasDelta ? "LU" : "LUFS", "dB", "dBTP", "LUFS", "dB", "acum"
    };

    auto top = area.removeFromTop ((area.getHeight() - 3) / 2);
    area.removeFromTop (3);
    for (int index = 0; index < 6; ++index)
    {
        auto& row = index < 3 ? top : area;
        const auto remaining = 3 - (index % 3);
        auto cell = row.removeFromLeft (row.getWidth() / remaining).reduced (2);
        drawMetric (g, cell, labels[(size_t) index],
                    optionValue (values[(size_t) index], available[(size_t) index]),
                    units[(size_t) index], family, context, hasDelta,
                    1, {}, -1.0f, {}, true,
                    index < 2 ? typography::TextRole::primaryValue
                              : typography::TextRole::secondaryValue);
    }
}

void View::paintLevel (juce::Graphics& g, juce::Rectangle<int> area,
                       bool includeChannelStrips)
{
    const auto& numbers = captureFrame ? observatoryFrame
        : levelReadout.read (observatoryFrame, juce::Time::getMillisecondCounterHiRes());
    const auto& meter = numbers.meter;
    const auto& summarySource = cumulativeMeterForDisplay();
    const auto& summaryMeter = captureFrame ? summarySource
        : levelReadout.summary (summarySource,
            &summarySource == &sessionCoverage.session ? sessionCoverage.summary_status : -1);
    const auto& numericWatch = captureFrame ? watchDisplay : levelReadout.watch (watchDisplay, watchDisplayAvailable);
    const auto& delta = numbers.delta;
    const bool currentAvailable = currentFactsAvailable();
    const bool cumulativeAvailable = cumulativeFactsAvailable();
    const bool summaryPending = sessionSummaryPending();
    const auto unsupported = [] (double rate, uint8_t kind) { return rate > 0.0 && ! kirin_hypha_metric_rate_supported (static_cast<uint32_t> (rate), kind); };
    const bool unsupportedCurrentTp = unsupported (meter.sample_rate, 0);
    const bool unsupportedSummaryTp = unsupported (summaryMeter.sample_rate, 0);
    const bool unsupportedCurrentLoudness = unsupported (meter.sample_rate, 1);
    const bool unsupportedSummaryLoudness = unsupported (summaryMeter.sample_rate, 1);
    const auto unsupportedRateText = i18n::tr ("Rate unsupported. Try a 48 kHz project");
    const auto rateCell = i18n::tr ("Try 48 kHz"); // the same reason where a cell has room for a word only
    const auto maximumBound = cumulativeAvailable && ! unsupportedSummaryTp ? sessionMaximumBoundText (&summaryMeter) : juce::String();
    const auto stoppedPeak = stoppedMaximumCoverage();
    const auto maximumValue = stoppedPeak.value_or (summaryMeter.max_true_peak);
    const bool maximumAvailable = cumulativeAvailable && ! unsupportedSummaryTp
        && (! summaryPending || maximumBound.isNotEmpty() || stoppedPeak.has_value());
    const bool iProcessedOnly = cumulativeAvailable
        && stopped_lra::integratedProcessedOnly (observatoryFrame, summaryMeter, summaryPending, stoppedLoudnessCoverage());
    const auto density = currentPreset().density;
    const auto context = presentationContext();
    const auto family = experienceFamily();
    const auto compact = family == ExperienceFamily::compactMeter;
    // 履歴の上の数字の面が、帯（図を大きく）か段 0（図を最大に）の形か。
    const auto split = includeChannelStrips || compact ? level_split::Form::tiers : levelSplit.form();
    const bool levelWide = ! includeChannelStrips && ! compact && levelSplit.wide();
    const auto paintCells = [&] (const std::vector<LevelCell>& cells) {
        std::vector<juce::Rectangle<int>> places;
        // 多チャンネルの 200% は右の縦のメーターが広く、8 つの枠では字が切れるので 2 行にする。
        if (split == level_split::Form::strip && (levelWide || area.getWidth() >= 440))
        {
            float total = 0.0f, used = 0.0f;
            for (const auto& cell : cells) total += stripWeight (cell, levelWide, area.getWidth());
            for (const auto& cell : cells)
            {
                const auto left = area.getX() + juce::roundToInt (area.getWidth() * used / total);
                used += stripWeight (cell, levelWide, area.getWidth());
                places.push_back (juce::Rectangle<int>::leftTopRightBottom (left, area.getY(),
                    area.getX() + juce::roundToInt (area.getWidth() * used / total), area.getBottom()).reduced (levelWide ? 2 : 1, 2));
            }
            paintLevelStrip (g, area, cells, places, family, context, levelWide);
        }
        else places = levelLinePlaces (area, cells, context, true, g);
        for (std::size_t i = 0; i < places.size(); ++i) metricHelpArea (places[i], cells[i].metric); };
    juce::Rectangle<int> channelStrips;
    if (includeChannelStrips && target() == ObservationTarget::absolute
        && (measurementOnlySurround || density == Density::standard || isFullDensity (density)))
        channelStrips = area.removeFromRight (
            measurementOnlySurround
                ? channelStripWidth (context,
                    density == Density::compact ? 126
                    : density == Density::focused ? 142
                    : density == Density::inspection ? 230 : 190)
                : isFullDensity (density)
                    ? channelStripWidth (context, density == Density::inspection ? 164 : 120)
                    : 62).reduced (2);
    const auto* w5 = w5LevelVisible() ? w5Level.current (observatoryFrame, juce::Time::getMillisecondCounterHiRes()) : nullptr;
    const bool levelDeltaAvailable = w5 || deltaFactsAvailable();
    if (target() == ObservationTarget::delta && split == level_split::Form::tiers)
    {
        const auto statusArea = area.removeFromTop (compact ? 20 : 24);
        g.setColour (COL_TEXT_SECONDARY);
        g.setFont (labelFont (context, typography::TextRole::status,
                              typography::Composition::facts));
        text_style::drawEllipsized (
            g, comparison_presentation::fittingLevelCondition (g.getCurrentFont(), statusArea.reduced (4, 1).getWidth(),
                observatoryFrame.comparison_state, observatoryFrame.comparison_reason,
                observatoryFrame.meter_stalled != 0, levelDeltaAvailable),
            statusArea.reduced (4, 1), juce::Justification::centred);
    }
    else if (split != level_split::Form::tiers) {}
    else if (compact && density != Density::compact)
    {
        auto summary = area.removeFromTop (20); // CURRENT / MAX; 100% is view-only
        summary.removeFromRight (72); // The CURRENT/MAX selector owns the far edge.
        if (chainSnapshotAvailable && target() == ObservationTarget::absolute)
            paintChainSummary (g, summary, chainSnapshot, chainPoints, context, true);
    }
    else if (density == Density::standard && target() == ObservationTarget::absolute)
    {
        const auto summary = area.removeFromTop (20);
        if (chainSnapshotAvailable)
            paintChainSummary (g, summary, chainSnapshot, chainPoints, context, false);
    }
    if (includeChannelStrips) // Without its history, the LEVEL frame owns the main window.
    {
        area.reduce (main_frame::inset(), main_frame::inset());
        main_frame::paint (g, area.toFloat());
    }
    if (target() == ObservationTarget::delta)
    {
        if (split != level_split::Form::tiers)
        {
            const std::array<double, 4> facts {
                W5LevelPresentation::choose (w5, 0, delta.lufs), W5LevelPresentation::choose (w5, 1, delta.lufs_s),
                W5LevelPresentation::choose (w5, 2, delta.true_peak), W5LevelPresentation::choose (w5, 3, delta.crest) };
            const std::array<const char*, 4> names { "M", "S", "TP", "CREST" }, units { "LU", "LU", "dB", "dB" };
            const std::array<level_metrics::Metric, 4> metrics { level_metrics::Metric::momentary,
                level_metrics::Metric::shortTerm, level_metrics::Metric::truePeak, level_metrics::Metric::crest };
            std::vector<LevelCell> cells;
            for (std::size_t i = 0; i < 4; ++i)
            {
                const bool rateMissing = i < 2 ? unsupportedCurrentLoudness : i == 2 && unsupportedCurrentTp;
                const auto value = optionValue (levelDeltaDisplayValue (facts[i]), levelDeltaAvailable && ! rateMissing);
                cells.push_back ({ hypha::delta() + names[i], valueText (value, 1, true), rateMissing ? "" : units[i], rateMissing ? rateCell : juce::String(),
                                   std::isfinite (value), true, metrics[i] });
            }
            paintCells (cells);
            return;
        }
        if (compact)
        {
            const std::array<double, 3> values {
                W5LevelPresentation::choose (w5, selectedShortTermLoudness ? 1u : 0u, selectedShortTermLoudness ? delta.lufs_s : delta.lufs),
                W5LevelPresentation::choose (w5, 2, delta.true_peak),
                W5LevelPresentation::choose (w5, 3, delta.crest)
            };
            const std::array<const char*, 3> labels {
                selectedShortTermLoudness ? "S" : "M", "TP", "CREST"
            };
            const std::array<const char*, 3> units { "LU", "dB", "dB" };
            const bool onePanel = density == Density::compact;
            if (onePanel) drawPanel (g, area, family);
            for (int index = 0; index < 3; ++index)
            {
                const auto row = metricHelpArea (onePanel ? compact_level_rows::take (area, 3-index)
                    : area.removeFromLeft (area.getWidth() / (3-index)).reduced (2),
                    index == 0 ? (selectedShortTermLoudness ? level_metrics::Metric::shortTerm : level_metrics::Metric::momentary)
                               : index == 1 ? level_metrics::Metric::truePeak : level_metrics::Metric::crest);
                const auto label = hypha::delta() + labels[(size_t) index];
                const bool rateMissing = (index == 1 && unsupportedCurrentTp) || (index == 0 && unsupportedCurrentLoudness);
                const auto value = optionValue (levelDeltaDisplayValue (values[(size_t) index]), levelDeltaAvailable && ! rateMissing);
                if (onePanel) compact_level_rows::paintRow (g, row, label, valueText (value, 1, true),
                    units[(size_t) index], {}, std::isfinite (value), context, rateMissing ? unsupportedRateText : juce::String(), false);
                else drawMetric (g, row, label, value, units[(size_t) index], family, context, true, 1, rateMissing ? unsupportedRateText : juce::String());
            }
            return;
        }
        const std::array<double, 4> values {
            W5LevelPresentation::choose (w5, 0, delta.lufs), W5LevelPresentation::choose (w5, 1, delta.lufs_s),
            W5LevelPresentation::choose (w5, 2, delta.true_peak), W5LevelPresentation::choose (w5, 3, delta.crest)
        };
        const std::array<const char*, 4> labels { "M", "S", "TP", "CREST" };
        const std::array<const char*, 4> units { "LU", "LU", "dB", "dB" };
        for (int index = 0; index < 4; ++index)
        {
            const bool rateMissing = index < 2 ? unsupportedCurrentLoudness : index == 2 && unsupportedCurrentTp;
            drawMetric (g, metricHelpArea (area.removeFromLeft (area.getWidth() / (4 - index)).reduced (2),
                        std::array { level_metrics::Metric::momentary, level_metrics::Metric::shortTerm,
                            level_metrics::Metric::truePeak, level_metrics::Metric::crest }[(size_t) index]),
                        hypha::delta() + labels[(size_t) index],
                        optionValue (levelDeltaDisplayValue (values[(size_t) index]), levelDeltaAvailable && ! rateMissing),
                        units[(size_t) index], family, context, true, 1, rateMissing ? unsupportedRateText : juce::String());
        }
        return;
    }

    const bool hasRateNotice = unsupportedCurrentTp || unsupportedSummaryTp || unsupportedCurrentLoudness || unsupportedSummaryLoudness;
    const int noticeHeight = 4 + 14 + 3 * 11; // The narrow support row needs three Japanese lines below its label.
    const auto mainHeight = compact ? area.getHeight() : split != level_split::Form::tiers ? 0
                                    : juce::jmin (juce::roundToInt (area.getHeight() * 0.58f),
                                                 hasRateNotice ? juce::jmax (0, area.getHeight() - noticeHeight) : area.getHeight());
    auto main = area.removeFromTop (mainHeight);
    if (compact)
    {
        area = main;
        const auto& watch = compactShowsMaximum
            ? numericWatch.maximum : numericWatch.current;
        const auto compactFactsAvailable = watchDisplayAvailable
            && (compactShowsMaximum ? cumulativeFactsAvailable() : currentFactsAvailable());
        const bool trackStem = selectedMeterContext
                            == meter_context::MeterContext::trackStem;
        // The loudness now (S), the programme so far (I; Crest for a track or stem) and the
        // highest true peak of the Meter Session. MAX switches S and Crest to their Watch
        // maxima; MAX TP is a maximum already.
        const std::array<double, 3> compactValues {
            watch.lufs_s,
            trackStem ? watch.crest : summaryMeter.lufs_i,
            maximumValue
        };
        const std::array<bool, 3> compactAvailable {
            compactFactsAvailable,
            trackStem ? compactFactsAvailable : cumulativeAvailable,
            maximumAvailable
        };
        const std::array<const char*, 3> compactLabels {
            compactShowsMaximum ? "MAX S" : "S",
            trackStem ? (compactShowsMaximum ? "MAX CREST" : "CREST") : "I",
            "MAX TP"
        };
        const std::array<const char*, 3> compactUnits {
            "LUFS", trackStem ? "dB" : "LUFS", "dBTP"
        };
        const std::array<level_metrics::Metric, 3> compactMetrics {
            level_metrics::Metric::shortTerm,
            trackStem ? level_metrics::Metric::crest : level_metrics::Metric::integrated,
            level_metrics::Metric::maximumTruePeak
        };
        const bool onePanel = density == Density::compact;
        if (onePanel) drawPanel (g, area, family);
        for (int index = 0; index < 3; ++index)
        {
            const auto i = static_cast<size_t> (index);
            const auto row = metricHelpArea (onePanel ? compact_level_rows::take (area, 3-index)
                : area.removeFromLeft (area.getWidth() / (3-index)).reduced (2), compactMetrics[i]);
            const auto bound = index == 2 ? maximumBound : juce::String();
            const bool rateMissing = (index == 2 && unsupportedSummaryTp) || (index == 0 && unsupportedCurrentLoudness) || (index == 1 && ! trackStem && unsupportedSummaryLoudness);
            const auto value = optionValue (compactValues[i], compactAvailable[i] && ! rateMissing);
            const auto missing = rateMissing ? unsupportedRateText : juce::String();
            if (onePanel) compact_level_rows::paintRow (g, row, compactLabels[i], valueText (value, 1, false),
                compactUnits[i], bound, std::isfinite (value), context, missing, true);
            else drawMetric (g, row, compactLabels[i], value, compactUnits[i], family, context,
                false, 1, missing, -1.0f, {}, false, typography::TextRole::primaryValue, bound);
        }
        if (! channelStrips.isEmpty())
            paintChannelStrips (g, channelStrips);
        return;
    }
    const bool trackStem = selectedMeterContext == meter_context::MeterContext::trackStem;
    const auto metricLayout = level_metrics::layoutFor (trackStem);
    const std::array<double, 3> mainValues {
        meter.lufs_m, meter.lufs_s,
        trackStem ? numericWatch.current.crest : summaryMeter.lufs_i
    };
    const std::array<bool, 3> mainAvailable {
        currentAvailable, currentAvailable,
        trackStem ? currentAvailable && watchDisplayAvailable : cumulativeAvailable
    };
    const std::array<const char*, 3> mainUnits {
        "LUFS", "LUFS", trackStem ? "dB" : "LUFS"
    };
    constexpr int mainCount = 3;
    for (int index = 0; index < mainCount && split == level_split::Form::tiers; ++index)
    {
        drawMetric (g, metricHelpArea (main.removeFromLeft (main.getWidth() / (mainCount - index)).reduced (2),
                    metricLayout.main[(size_t) index]),
                    level_metrics::label (metricLayout.main[(size_t) index]),
                    optionValue (mainValues[(size_t) index], mainAvailable[(size_t) index] && !(index < 2 ? unsupportedCurrentLoudness : ! trackStem && unsupportedSummaryLoudness)),
                    mainUnits[(size_t) index], family, context,
                    false, 1, (index < 2 ? unsupportedCurrentLoudness : ! trackStem && unsupportedSummaryLoudness) ? unsupportedRateText : juce::String(), isFullDensity (density) ? 0.42f : -1.0f,
                    ! trackStem && index == 2 && iProcessedOnly ? juce::String ("So far") : juce::String(),
                    isFullDensity (density), typography::TextRole::primaryValue, {}, levelWide);
    }

    // Every cell but the fourth keeps its place in TRACK and 2MIX: I for a track, PLR for the mix.
    const std::array<double, 5> supportValues {
        numericWatch.current.psr, meter.true_peak, maximumValue,
        trackStem ? summaryMeter.lufs_i
            : optionValue (stoppedPeak ? *stoppedPeak - summaryMeter.lufs_i : summaryMeter.plr,
                ! summaryPending && maximumBound.isEmpty()),
        summaryMeter.lra
    };
    const auto shownLraState = stopped_lra::shownState (observatoryFrame, summaryMeter);
    const auto lraProcessedOnly = cumulativeAvailable
        && stopped_lra::processedOnly (observatoryFrame, summaryMeter,
            settledPausedCoverage() || stoppedLoudnessCoverage());
    const std::array<bool, 5> supportAvailable {
        currentAvailable && watchDisplayAvailable, currentAvailable, maximumAvailable, cumulativeAvailable,
        cumulativeAvailable && shownLraState == KIRIN_LRA_READY
    };
    const std::array<const char*, 5> supportUnits { "dB", "dBTP", "dBTP", trackStem ? "LUFS" : "dB", "LU" };
    constexpr int supportCount = 5;
    // The song's PSR under the PSR of now: one figure for the whole song, read where it is loudest.
    const auto songText = "SONG " + (cumulativeAvailable && std::isfinite (summaryMeter.song_psr)
        ? valueText (summaryMeter.song_psr, 1, false) : juce::String ("---"));
    if (split != level_split::Form::tiers)
    {
        // 帯と段 0: 上の 3 つと下の 5 つを同じ順の 1 列に。値の条件と注の語は 2 段の時と同じ。
        std::vector<LevelCell> cells;
        const juce::String soFar ("So far");
        for (std::size_t i = 0; i < 3; ++i)
        {
            const bool rateMissing = i < 2 ? unsupportedCurrentLoudness : ! trackStem && unsupportedSummaryLoudness;
            const auto value = optionValue (mainValues[i], mainAvailable[i] && ! rateMissing);
            cells.push_back ({ level_metrics::label (metricLayout.main[i]), valueText (value, 1, false), rateMissing ? "" : mainUnits[i],
                               rateMissing ? rateCell : ! trackStem && i == 2 && iProcessedOnly ? soFar : juce::String(),
                               std::isfinite (value), true, metricLayout.main[i] });
        }
        for (std::size_t i = 0; i < 5; ++i)
        {
            const auto metric = metricLayout.support[i];
            const bool rateMissing = (unsupportedCurrentTp && (i == 0 || i == 1))
                || (unsupportedSummaryTp && (i == 2 || (i == 3 && ! trackStem)))
                || (unsupportedCurrentLoudness && i == 0) || (unsupportedSummaryLoudness && (i == 3 || i == 4));
            const bool warming = ! rateMissing && i == 4 && cumulativeAvailable && shownLraState == KIRIN_LRA_WARMING;
            const bool maximum = metric == level_metrics::Metric::maximumTruePeak;
            const auto value = optionValue (supportValues[i], supportAvailable[i] && ! rateMissing);
            const bool bounded = ! rateMissing && maximum && maximumBound.isNotEmpty();
            auto note = metric == level_metrics::Metric::psr ? songText + " dB" : juce::String();
            if ((i == 4 && lraProcessedOnly) || (trackStem && i == 3 && iProcessedOnly)) note = soFar;
            if (rateMissing) note = rateCell;
            auto shown = bounded ? maximumBound : valueText (value, 1, false);
            if (warming) { shown = hypha::emDash(); note = warmingLra (observatoryFrame); }
            cells.push_back ({ level_metrics::label (metric), shown, warming || rateMissing ? "" : supportUnits[i], note,
                               bounded || std::isfinite (value),
                               metric == level_metrics::Metric::truePeak && split == level_split::Form::line, metric, warming,
                               bounded ? maximumBound : juce::String(), compact });
        }
        // 段 0 の行は、同じ単位が続く所を最後の 1 つにまとめる（M・S・I の LUFS）。
        if (split == level_split::Form::line)
            for (std::size_t i = 0; i < 2; ++i)
                if (cells[i].unit == cells[i + 1].unit)
                { cells[i].signedUnit = cells[i].unit == "LUFS"; cells[i].unit.clear(); }
        paintCells (cells);
        if (! channelStrips.isEmpty())
            paintChannelStrips (g, channelStrips);
        return;
    }
    for (int index = 0; index < supportCount; ++index)
    {
        constexpr auto lraIndex = 4;
        const auto warming = index == lraIndex && cumulativeAvailable
                          && shownLraState == KIRIN_LRA_WARMING;
        const bool rateMissing = (unsupportedCurrentTp && (index == 0 || index == 1))
            || (unsupportedSummaryTp && (index == 2 || (index == 3 && ! trackStem)))
            || (unsupportedCurrentLoudness && index == 0) || (unsupportedSummaryLoudness && (index == 3 || index == 4));
        const auto warmingText = rateMissing ? unsupportedRateText : warming
            ? warmingLra (observatoryFrame)
            : juce::String();
        drawMetric (g, metricHelpArea (area.removeFromLeft (
                        area.getWidth() / (supportCount - index)).reduced (2),
                        metricLayout.support[(size_t) index]),
                    level_metrics::label (metricLayout.support[(size_t) index]),
                    optionValue (supportValues[(size_t) index], supportAvailable[(size_t) index] && ! rateMissing),
                    supportUnits[(size_t) index], family, context,
                    false, 1, warmingText, isFullDensity (density) ? 0.54f : -1.0f,
                    metricLayout.support[(size_t) index] == level_metrics::Metric::psr && ! rateMissing ? songText
                        : (index == lraIndex && lraProcessedOnly)
                            || (trackStem && index == 3 && iProcessedOnly) ? juce::String ("So far") : juce::String(),
                    true, typography::TextRole::secondaryValue,
                    metricLayout.support[(size_t) index] == level_metrics::Metric::maximumTruePeak
                        ? maximumBound : juce::String(), levelWide);
    }
    if (! channelStrips.isEmpty())
        paintChannelStrips (g, channelStrips);
}

#include "HyphaObservatoryLevelHistoryImpl.h"
}
