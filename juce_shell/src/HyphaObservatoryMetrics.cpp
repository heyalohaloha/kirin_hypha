#include "HyphaObservatoryView.h"

#include "HyphaCaptureHistoryPainter.h"
#include "HyphaChainSummaryText.h"
#include "HyphaChannelReadoutLayout.h"
#include "HyphaComparisonPresentation.h"
#include "HyphaCompactLevelRows.h"
#include "HyphaLevelMetricContract.h"
#include "HyphaLevelValueText.h"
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

void drawMetric (juce::Graphics& g,
                 juce::Rectangle<int> area,
                 const juce::String& label,
                 double value,
                 const juce::String& unit,
                 ExperienceFamily family,
                 presentation::Context presentation,
                 bool signedValue = false,
                 int decimals = 1,
                 const juce::String& textOverride = {},
                 float panelOpacity = -1.0f,
                 const juce::String& auxiliaryText = {},
                 bool verticalStack = false,
                 typography::TextRole valueRole = typography::TextRole::primaryValue,
                 const juce::String& lowerBound = {})
{
    using namespace maximum_peak_display;
    drawPanel (g, area, family, panelOpacity);
    const auto labelType = labelFont (presentation, typography::TextRole::metricLabel, typography::Composition::facts);
    const auto unitType = labelFont (presentation, typography::TextRole::unit, typography::Composition::facts);
    const auto numberType = monoFont (presentation, valueRole, typography::Composition::facts);
    const auto numeric = valueText (value, decimals, signedValue);
    const auto present = std::isfinite (value) || lowerBound.isNotEmpty();
    if (verticalStack)
    {
        const auto labelHeight = juce::jlimit (14, 18, area.getHeight() / 4);
        const auto unitHeight = juce::jlimit (14, 16, area.getHeight() / 5);
        const auto labelArea = area.removeFromTop (labelHeight);
        const auto unitArea = area.removeFromBottom (textOverride.isEmpty() ? unitHeight : 0);
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (labelFont (presentation, typography::TextRole::metricLabel, typography::Composition::facts));
        text_style::drawText (g, label, labelArea.reduced (4, 0), juce::Justification::centred);
        g.setColour (present || textOverride.startsWith ("Preparing ") ? COL_OBSERVATORY_VALUE : COL_MUTED);
        const auto unitBox = unitArea.reduced (3, 0).toFloat();
        const auto peak = appearance (unit, lowerBound, unitType, unitBox.getWidth());
        if (textOverride.isNotEmpty())
            bounded_text::metricState (g, textOverride, area.reduced (4, 0).toFloat(), presentation,
                                       valueRole, juce::Justification::centred);
        else
            paintNumber (g, numberType, numeric, lowerBound, peak.prefix,
                         area.reduced (4, 0).toFloat(), juce::Justification::centred);
        g.setFont (labelFont (presentation, typography::TextRole::unit, typography::Composition::facts));
        // A second figure of the same quantity (PSR's SONG) takes the unit row, with the unit when
        // both fit.
        const auto withUnit = auxiliaryText + " " + unit;
        const auto bottom = auxiliaryText.isEmpty() ? peak.unit
            : text_style::shownWidth (g.getCurrentFont(), withUnit) <= unitArea.getWidth() - 6
                ? withUnit : auxiliaryText;
        g.setColour (auxiliaryText.isEmpty() ? COL_TEXT_TERTIARY : COL_TEXT_SECONDARY);
        if (textOverride.isEmpty())
            paintUnit (g, bottom, lowerBound, unitBox, juce::Justification::centred);
        return;
    }
    const auto labelArea = area.removeFromTop (juce::jmax (14, area.getHeight() / 4));
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (presentation, typography::TextRole::metricLabel, typography::Composition::facts));
    const auto labelBox = labelArea.reduced (6, 1).toFloat();
    const auto labelWidth = std::ceil (text_style::shownWidth (labelType, label)) + 1.0f;
    text_style::drawText (g, label, lowerBound.isNotEmpty() && area.getWidth() < 180
        ? labelBox.withWidth (juce::jmin (labelBox.getWidth(), labelWidth)) : labelBox, juce::Justification::centredLeft);
    if (auxiliaryText.isNotEmpty())
    {
        const auto auxiliaryHeight = juce::jlimit (10, 14, area.getHeight() / 3);
        const auto auxiliaryArea = area.removeFromBottom (auxiliaryHeight);
        g.setColour (COL_TEXT_SECONDARY);
        g.setFont (labelFont (presentation, typography::TextRole::status,
                              typography::Composition::facts));
        text_style::drawText (g, auxiliaryText, auxiliaryArea.reduced (6, 0),
                    juce::Justification::centredRight);
    }
    if (textOverride.isNotEmpty())
    {
        g.setColour (COL_MUTED);
        bounded_text::metricState (g, textOverride, area.reduced (5, 0).toFloat(), presentation,
                                   valueRole, juce::Justification::centred);
        return;
    }
    if (area.getWidth() < 180)
    {
        auto unitBox = labelArea.reduced (6, 1).toFloat();
        if (lowerBound.isNotEmpty())
            unitBox.removeFromLeft (juce::jmin (unitBox.getWidth(),
                labelWidth + 4.0f));
        const auto peak = appearance (unit, lowerBound, unitType, unitBox.getWidth());
        g.setFont (labelFont (presentation, typography::TextRole::unit, typography::Composition::facts));
        paintUnit (g, peak.unit, lowerBound, unitBox, juce::Justification::centredRight);
        g.setColour (present ? COL_NORMAL : COL_MUTED);
        paintNumber (g, numberType, numeric, lowerBound, peak.prefix,
                     area.reduced (5, 0).toFloat(), juce::Justification::centred);
        return;
    }
    const auto unitBox = area.removeFromRight (juce::jmin (46, area.getWidth() / 3)).reduced (2, 0).toFloat();
    const auto peak = appearance (unit, lowerBound, unitType, unitBox.getWidth());
    g.setColour (present ? COL_NORMAL : COL_MUTED);
    paintNumber (g, numberType, numeric, lowerBound, peak.prefix,
                 area.reduced (5, 0).toFloat(), juce::Justification::centredRight);
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (presentation, typography::TextRole::unit, typography::Composition::facts));
    paintUnit (g, peak.unit, lowerBound, unitBox, juce::Justification::centredLeft);
}

double optionValue (double value, bool available)
{
    return available && std::isfinite (value)
        ? value : std::numeric_limits<double>::quiet_NaN();
}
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
    const auto maximumBound = cumulativeAvailable ? sessionMaximumBoundText (&summaryMeter) : juce::String();
    const bool maximumAvailable = cumulativeAvailable && (! summaryPending || maximumBound.isNotEmpty());
    const auto density = currentPreset().density;
    const auto context = presentationContext();
    const auto family = experienceFamily();
    const auto compact = family == ExperienceFamily::compactMeter;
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
    const bool unavailableComparison = target() == ObservationTarget::delta && !levelDeltaAvailable;
    if (unavailableComparison)
    {
        const auto statusArea = area.removeFromTop (compact ? 20 : 24);
        g.setColour (COL_TEXT_SECONDARY);
        g.setFont (labelFont (context, typography::TextRole::status,
                              typography::Composition::facts));
        text_style::drawEllipsized (
            g,
            comparison_presentation::statusText (observatoryFrame.comparison_state,
                                                  observatoryFrame.comparison_reason, observatoryFrame.meter_stalled != 0),
            statusArea.reduced (4, 1), juce::Justification::centred);
    }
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
                const auto value = optionValue (levelDeltaDisplayValue (values[(size_t) index]), levelDeltaAvailable);
                if (onePanel) compact_level_rows::paintRow (g, row, label, valueText (value, 1, true),
                    units[(size_t) index], {}, std::isfinite (value), context);
                else drawMetric (g, row, label, value, units[(size_t) index], family, context, true);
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
            drawMetric (g, metricHelpArea (area.removeFromLeft (area.getWidth() / (4 - index)).reduced (2),
                        std::array { level_metrics::Metric::momentary, level_metrics::Metric::shortTerm,
                            level_metrics::Metric::truePeak, level_metrics::Metric::crest }[(size_t) index]),
                        hypha::delta() + labels[(size_t) index],
                        optionValue (levelDeltaDisplayValue (values[(size_t) index]), levelDeltaAvailable),
                        units[(size_t) index], family, context, true);
        return;
    }

    const auto mainHeight = compact ? area.getHeight()
                                    : juce::roundToInt (area.getHeight() * 0.58f);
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
            summaryMeter.max_true_peak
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
            const auto value = optionValue (compactValues[i], compactAvailable[i]);
            const auto bound = index == 2 ? maximumBound : juce::String();
            if (onePanel) compact_level_rows::paintRow (g, row, compactLabels[i], valueText (value, 1, false),
                compactUnits[i], bound, std::isfinite (value), context);
            else drawMetric (g, row, compactLabels[i], value, compactUnits[i], family, context,
                false, 1, {}, -1.0f, {}, false, typography::TextRole::primaryValue, bound);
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
    for (int index = 0; index < mainCount; ++index)
    {
        drawMetric (g, metricHelpArea (main.removeFromLeft (main.getWidth() / (mainCount - index)).reduced (2),
                    metricLayout.main[(size_t) index]),
                    level_metrics::label (metricLayout.main[(size_t) index]),
                    optionValue (mainValues[(size_t) index], mainAvailable[(size_t) index]),
                    mainUnits[(size_t) index], family, context,
                    false, 1, {}, isFullDensity (density) ? 0.42f : -1.0f,
                    {}, isFullDensity (density));
    }

    // Every cell but the fourth keeps its place in TRACK and 2MIX: I for a track, PLR for the mix.
    const std::array<double, 5> supportValues {
        numericWatch.current.psr, meter.true_peak, summaryMeter.max_true_peak,
        trackStem ? summaryMeter.lufs_i : optionValue (summaryMeter.plr, ! summaryPending),
        summaryMeter.lra
    };
    const std::array<bool, 5> supportAvailable {
        currentAvailable && watchDisplayAvailable, currentAvailable, maximumAvailable, cumulativeAvailable,
        cumulativeAvailable && observatoryFrame.lra_state == KIRIN_LRA_READY
    };
    const std::array<const char*, 5> supportUnits { "dB", "dBTP", "dBTP", trackStem ? "LUFS" : "dB", "LU" };
    constexpr int supportCount = 5;
    // The song's PSR under the PSR of now: one figure for the whole song, read where it is loudest.
    const auto songText = "SONG " + (cumulativeAvailable && std::isfinite (summaryMeter.song_psr)
        ? juce::String (summaryMeter.song_psr, 1) : juce::String ("---"));
    for (int index = 0; index < supportCount; ++index)
    {
        constexpr auto lraIndex = 4;
        const auto warming = index == lraIndex && cumulativeAvailable
                          && observatoryFrame.lra_state == KIRIN_LRA_WARMING;
        const auto warmingText = warming
            ? "Preparing " + juce::String ((int) std::floor (observatoryFrame.lra_elapsed_seconds)) + " s"
            : juce::String();
        drawMetric (g, metricHelpArea (area.removeFromLeft (
                        area.getWidth() / (supportCount - index)).reduced (2),
                        metricLayout.support[(size_t) index]),
                    level_metrics::label (metricLayout.support[(size_t) index]),
                    optionValue (supportValues[(size_t) index], supportAvailable[(size_t) index]),
                    supportUnits[(size_t) index], family, context,
                    false, 1, warmingText, isFullDensity (density) ? 0.54f : -1.0f,
                    metricLayout.support[(size_t) index] == level_metrics::Metric::psr ? songText : juce::String(),
                    true, typography::TextRole::secondaryValue,
                    metricLayout.support[(size_t) index] == level_metrics::Metric::maximumTruePeak
                        ? maximumBound : juce::String());
    }
    if (! channelStrips.isEmpty())
        paintChannelStrips (g, channelStrips);
}

void View::paintLevelWithHistory (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto inspection = getWidth() >= 900;
    juce::Rectangle<int> channelStrips;
    if (target() == ObservationTarget::absolute)
        channelStrips = area.removeFromRight (channelStripWidth (
            presentationContext(), measurementOnlySurround ? (inspection ? 230 : 190)
                                                            : (inspection ? 126 : 116))).reduced (2);

    const auto historyArea = levelHistoryBounds (area);
    auto metricsArea = area.withBottom (historyArea.getY() - 4);
    paintLevel (g, metricsArea, false);
    levelHistoryArea = historyArea.reduced (2);
    if (! captureFrame) levelHistoryArea.removeFromTop (22);
    levelHistoryArea.reduce (main_frame::inset(), main_frame::inset()); // LEVEL's main window, in its frame
    const auto maximumMomentary = target() == ObservationTarget::absolute
                               && cumulativeFactsAvailable()
                               && std::isfinite (observatoryFrame.meter.max_lufs_m)
        ? juce::String ("MAX M ") + juce::String (observatoryFrame.meter.max_lufs_m, 1) + " LUFS"
        : juce::String();
    const auto held = levelInspection.held();
    if (! levelHistoryFactsAvailable())
    {
        static const std::vector<KirinMeterHistoryEntry> noVerifiedHistory;
        capture_history::paint (g, levelHistoryArea, noVerifiedHistory, true,
            static_cast<double> (observatoryFrame.meter.sample_rate), presentationContext(), std::nullopt,
            comparison_presentation::statusText (observatoryFrame.comparison_state, observatoryFrame.comparison_reason));
        return;
    }
    capture_history::paint (g, levelHistoryArea, held ? levelInspection.snapshot : history,
                            target() == ObservationTarget::delta,
                            held ? levelInspection.sampleRate : static_cast<double> (observatoryFrame.meter.sample_rate),
                            presentationContext(),
                            held ? levelInspection.index : captureFrame ? std::nullopt : hoveredLevelHistoryIndex,
                            held ? juce::String ("HOLD") : hoveredLevelHistoryIndex ? juce::String() : maximumMomentary,
                            frameAvailable ? &observatoryFrame.meter : nullptr,
                            held && levelInspection.chainSnapshot.count > 0u
                                ? &levelInspection.chainSnapshot
                                : chainSnapshotAvailable && ! held ? &chainSnapshot : nullptr,
                            held && ! levelInspection.chainPoints.empty()
                                ? &levelInspection.chainPoints
                                : chainSnapshotAvailable && ! held ? &chainPoints : nullptr,
                            &chainGeometry,
                            held && ! levelInspection.index ? levelInspection.selectedChain() : nullptr,
                            ! held && ! captureFrame && nowReadout.mask (target() == ObservationTarget::delta));
    if (! channelStrips.isEmpty())
        paintChannelStrips (g, channelStrips);
}
}
