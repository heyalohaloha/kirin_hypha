#include "HyphaReferenceVisuals.h"
#include "HyphaReferenceCBandPlot.h"
#include "HyphaReferenceCheckNow.h"
#include "HyphaReferenceHelp.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaReferenceAWindowControl.h"
#include "HyphaReferenceChartReading.h"
#include "HyphaReferenceWindowMaterial.h"

#include "HyphaReferenceComponent.h"
#include "HyphaReferenceLegend.h"
#include "HyphaReferenceCueSummary.h"
#include "HyphaReferenceFrequencyTicks.h"
#include "HyphaReferenceRangeStrips.h"
#include "HyphaReferenceVisualLayout.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#include <algorithm>
#include <cmath>

namespace hypha::reference_ui
{
namespace
{
using c_band_plot::logX;
using c_band_plot::paintInsideCBands;
using Measurement = reference_audition::RuntimeDetailedMeasurement;
using NullableSeries = reference_audition::RuntimeNullableIntegerSeries;

constexpr double minimumSpectrumDb = -120.0;
constexpr double maximumSpectrumDb = 6.0;

void panel (juce::Graphics& g, juce::Rectangle<float> area)
{
    surface_material::paintPanel (g, area, 0.72f);
}

juce::Rectangle<float> chartArea (juce::Graphics& g, juce::Rectangle<float> area,
                                  const juce::String& heading,
                                  const juce::String& detail,
                                  presentation::Context presentation, juce::Rectangle<float> window,
                                  int legendFirstExtra = 0, const State* playback = nullptr)
{
    panel (g, area);
    window_material::paintInterior (g, window, area);
    const auto header = referenceHeaderLayout (area, heading, detail, presentation, legendFirstExtra);
    paintReferenceHeader (g, area, heading, detail, presentation, legendFirstExtra);
    if (playback != nullptr && header.height == 28.0f)
    {
        const auto legend = labelFont (presentation, typography::TextRole::legend, typography::Composition::visualization);
        const auto cells = referenceLegendCells (legend, referenceLegendParts (detail), header.legend.getWidth(), legendFirstExtra);
        auto available = header.legend;
        int used = 0;
        for (const auto& cell : cells) used = std::max (used, cell.area.getRight());
        available.removeFromLeft (used + 8);
        const auto font = labelFont (presentation, typography::TextRole::readout, typography::Composition::information);
        for (const auto& candidate : checkNowLines (*playback))
        {
            // Header already contains the comparison legend. Keep only the playback clause.
            const auto prefix = i18n::current() == i18n::Language::japanese ? juce::String (" ") : juce::String ("  /  ");
            const auto divider = prefix + i18n::tr ("Compared: %1 and %2").upToFirstOccurrenceOf ("%1", false, false);
            const auto text = candidate.upToFirstOccurrenceOf (divider, false, false);
            if (text_style::shownWidth (font, text, text_style::LabelPolicy::fixed) <= float (available.getWidth()))
            {
                g.setFont (minimumLabelFont (font, font.getHeight())); g.setColour (COL_NORMAL);
                text_style::drawText (g, text, available.toFloat(), juce::Justification::centredRight, false, text_style::LabelPolicy::fixed);
                break;
            }
        }
    }
    auto chart = area.reduced (10.0f, 8.0f);
    g.setColour (COL_MUTED.withAlpha (0.10f));
    for (int line = 1; line < 4; ++line)
    {
        const auto y = chart.getY() + chart.getHeight() * line / 4.0f;
        g.drawHorizontalLine (juce::roundToInt (y), chart.getX(), chart.getRight());
    }
    return chart;
}

void unavailable (juce::Graphics& g, juce::Rectangle<float> area,
                  presentation::Context presentation)
{
    g.setColour (presentation.referenceCheck ? COL_NORMAL : COL_TEXT_SECONDARY.withAlpha (0.92f));
    g.setFont (labelFont (presentation, typography::TextRole::status,
                          typography::Composition::visualization));
    const bool midCheck = presentation.referenceCheck && presentation.density == observatory::Density::observatory;
    text_style::drawEllipsized (g, midCheck ? i18n::tr ("Graph is unavailable.") : juce::String ("NO DATA"), area.toNearestInt(),
                                juce::Justification::centred);
}

float dbY (double db, juce::Rectangle<float> area)
{
    const auto bounded = juce::jlimit (minimumSpectrumDb, maximumSpectrumDb, db);
    return area.getBottom() - static_cast<float> (
        (bounded - minimumSpectrumDb) / (maximumSpectrumDb - minimumSpectrumDb))
        * area.getHeight();
}

template <typename Values>
juce::Path spectrumPath (const std::vector<double>& frequencies, const Values& values,
                         double minimumHz, double maximumHz,
                         juce::Rectangle<float> area, double divisor)
{
    juce::Path path;
    bool started = false;
    const auto count = std::min (frequencies.size(), values.size());
    for (size_t index = 0; index < count; ++index)
    {
        if (frequencies[index] < minimumHz || frequencies[index] > maximumHz)
            continue;
        const auto x = logX (frequencies[index], minimumHz, maximumHz, area);
        const auto y = dbY (static_cast<double> (values[index]) / divisor, area);
        if (! started) { path.startNewSubPath (x, y); started = true; }
        else path.lineTo (x, y);
    }
    return path;
}

juce::Path nullableSpectrumPath (const std::vector<double>& frequencies,
                                 const std::vector<std::optional<std::int64_t>>& values,
                                 double minimumHz, double maximumHz,
                                 juce::Rectangle<float> area)
{
    juce::Path path;
    bool started = false;
    const auto count = std::min (frequencies.size(), values.size());
    for (size_t index = 0; index < count; ++index)
    {
        if (! values[index] || frequencies[index] < minimumHz || frequencies[index] > maximumHz)
        {
            started = false;
            continue;
        }
        const auto point = juce::Point<float> {
            logX (frequencies[index], minimumHz, maximumHz, area),
            dbY (static_cast<double> (*values[index]) / 1000.0, area),
        };
        if (! started) { path.startNewSubPath (point); started = true; }
        else path.lineTo (point);
    }
    return path;
}

// The curves of the chart that are not profile summaries, as it draws them.
std::vector<ReadCurve> readableCurves (const State& state, double minimumHz, double maximumHz)
{
    std::vector<ReadCurve> curves;
    if (const auto count = state.liveSpectrumDbfs.size(); count > 0u
        && state.liveSpectrumMinimumHz > 0.0f && state.liveSpectrumMaximumHz > state.liveSpectrumMinimumHz)
    {
        std::vector<double> centers;
        for (size_t index = 0; index < count; ++index)
            centers.push_back (state.liveSpectrumMinimumHz * std::pow (
                state.liveSpectrumMaximumHz / state.liveSpectrumMinimumHz,
                (static_cast<double> (index) + 0.5) / static_cast<double> (count)));
        curves.push_back (drawnCurve ("A", COL_FLORA_BR, centers, state.liveSpectrumDbfs, 0.0,
                                      minimumHz, maximumHz));
    }
    if (state.detailedMeasurement && state.detailedMeasurement->spectrum)
    {
        const auto& spectrum = *state.detailedMeasurement->spectrum;
        std::vector<float> levels;
        for (const auto level : spectrum.medianMillidbfs)
            levels.push_back (static_cast<float> (level) / 1000.0f);
        curves.push_back (drawnCurve ("TRACK", COL_SPECTRUM_DELTA, spectrum.bandCentersHz, levels, 0.0,
                                      minimumHz, maximumHz));
    }
    return curves;
}

bool drawSpectrum (juce::Graphics& g, juce::Rectangle<float> bounds,
                   const State& state, bool lowOnly, presentation::Context presentation,
                   juce::Rectangle<float> window)
{
    const double minimumHz = 20.0;
    const double maximumHz = lowOnly ? 300.0 : 20'000.0;
    // C の Cue の値があれば「Cue 対 A の同じ長さの直近」を同じ定義・同じ音量で比べる。
    if (state.separateComparisons && state.comparisonSlot == 2 && state.cueKirin)
    {
        const juce::String heading = lowOnly ? "LOW FREQUENCY" : "SPECTRUM";
        auto cueArea = chartArea (g, bounds, heading, cueChartLegend (bounds, heading, state, presentation), presentation, window,
                                  AWindowControl::arrowWidth, &state);
        const bool insideBands = ! lowOnly && presentation.logicalWidth >= 600
            && cueComparisonWindowReady (state) && std::isfinite (chartGainDb (state));
        paintFrequencyTicks (g, cueArea, minimumHz, maximumHz, presentation);  // どこが何 Hz か（2026-10-04）
        if (paintCueSpectrum (g, cueArea, state, minimumHz, maximumHz, presentation))
        {
            auto bandRow = cueArea.withTrimmedBottom (14.0f).withTrimmedTop (juce::jmax (0.0f, cueArea.getHeight() - 30.0f));
            // Keep the measured tooltip above the optional numerical overlay.
            if (insideBands && ! cueArea.contains (state.chartPointer)) paintInsideCBands (g, bandRow, state, presentation);
            return true;
        }
        unavailable (g, cueArea, presentation);
        return false;
    }
    auto area = chartArea (g, bounds, lowOnly ? "LOW FREQUENCY" : "SPECTRUM",
                           state.separateComparisons && state.comparisonSlot == 2 ? "A LIVE / C TRACK"
                               : state.separateComparisons && state.comparisonSlot == 3 ? "A / B" : "A / V", presentation, window);
    bool drew = false;
    for (const auto& profile : state.profiles)
    {
        if (profile == nullptr) continue;
        const auto view = profile->views.find ("spectrum");
        if (view == profile->views.end()) continue;
        const auto series = view->second.series.find ("level_millidbfs");
        if (series == view->second.series.end()) continue;
        const auto median = nullableSpectrumPath (view->second.axis, series->second.median,
                                                  minimumHz, maximumHz, area);
        g.setColour (COL_GUIDE.withAlpha (0.28f));
        g.strokePath (median, juce::PathStrokeType (1.0f));
        drew = true;
    }
    if (state.detailedMeasurement && state.detailedMeasurement->spectrum)
    {
        const auto& spectrum = *state.detailedMeasurement->spectrum;
        const auto lower = spectrumPath (spectrum.bandCentersHz, spectrum.p10Millidbfs,
                                         minimumHz, maximumHz, area, 1000.0);
        const auto median = spectrumPath (spectrum.bandCentersHz, spectrum.medianMillidbfs,
                                          minimumHz, maximumHz, area, 1000.0);
        const auto upper = spectrumPath (spectrum.bandCentersHz, spectrum.p90Millidbfs,
                                         minimumHz, maximumHz, area, 1000.0);
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.18f));
        g.strokePath (lower, juce::PathStrokeType (0.8f));
        g.strokePath (upper, juce::PathStrokeType (0.8f));
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.82f));
        g.strokePath (median, juce::PathStrokeType (1.5f));
        drew = true;
    }
    if (! state.liveSpectrumDbfs.empty()
        && state.liveSpectrumMinimumHz > 0.0f
        && state.liveSpectrumMaximumHz > state.liveSpectrumMinimumHz)
    {
        juce::Path live;
        bool started = false;
        const auto count = state.liveSpectrumDbfs.size();
        for (size_t index = 0; index < count; ++index)
        {
            const auto fraction = (static_cast<double> (index) + 0.5) / static_cast<double> (count);
            const auto frequency = state.liveSpectrumMinimumHz
                * std::pow (state.liveSpectrumMaximumHz / state.liveSpectrumMinimumHz, fraction);
            if (frequency < minimumHz || frequency > maximumHz) continue;
            const auto point = juce::Point<float> {
                logX (frequency, minimumHz, maximumHz, area),
                dbY (state.liveSpectrumDbfs[index], area),
            };
            if (! started) { live.startNewSubPath (point); started = true; }
            else live.lineTo (point);
        }
        g.setColour (COL_FLORA_BR.withAlpha (0.92f));
        g.strokePath (live, juce::PathStrokeType (1.25f));
        drew = true;
    }
    if (! drew) unavailable (g, area, presentation);
    else
        paintChartReading (g, area, minimumHz, maximumHz, state.chartPointer,
                           readableCurves (state, minimumHz, maximumHz),
                           [area] (float level) { return dbY (level, area); }, presentation);
    return drew;
}

bool drawWaveform (juce::Graphics& g, juce::Rectangle<float> bounds, const State& state,
                   presentation::Context presentation, juce::Rectangle<float> window)
{
    auto area = chartArea (g, bounds, "WAVEFORM", state.separateComparisons ? roleLetter (state.comparisonSlot) : "B", presentation, window);
    if (! state.detailedMeasurement || ! state.detailedMeasurement->waveform)
    {
        unavailable (g, area, presentation);
        return false;
    }
    const auto& waveform = *state.detailedMeasurement->waveform;
    if (waveform.samplePeakMillidbfs.empty() || waveform.samplePeakMillidbfs.front().empty())
    {
        unavailable (g, area, presentation);
        return false;
    }
    const auto bins = waveform.samplePeakMillidbfs.front().size();
    juce::Path peak;
    for (size_t index = 0; index < bins; ++index)
    {
        double value = 0.0;
        for (const auto& channel : waveform.samplePeakMillidbfs)
            value = std::max (value, std::pow (10.0, channel[index] / 20'000.0));
        const auto x = area.getX() + area.getWidth() * static_cast<float> (index)
                                  / static_cast<float> (std::max<size_t> (1, bins - 1));
        const auto y = area.getCentreY() - static_cast<float> (value) * area.getHeight() * 0.46f;
        if (index == 0) peak.startNewSubPath (x, y); else peak.lineTo (x, y);
    }
    for (size_t reverse = bins; reverse-- > 0;)
    {
        double value = 0.0;
        for (const auto& channel : waveform.samplePeakMillidbfs)
            value = std::max (value, std::pow (10.0, channel[reverse] / 20'000.0));
        const auto x = area.getX() + area.getWidth() * static_cast<float> (reverse)
                                  / static_cast<float> (std::max<size_t> (1, bins - 1));
        peak.lineTo (x, area.getCentreY() + static_cast<float> (value) * area.getHeight() * 0.46f);
    }
    peak.closeSubPath();
    g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.24f));
    g.fillPath (peak);
    g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.74f));
    g.strokePath (peak, juce::PathStrokeType (0.8f));
    return true;
}

const NullableSeries* timelineSeries (const Measurement& measurement,
                                      const juce::String& binding,
                                      juce::String& title, juce::String& seriesName,
                                      double& minimum, double& maximum)
{
    const reference_audition::RuntimeMeasurementTimeline* timeline = nullptr;
    if (binding == "loudness" && measurement.loudness)
    {
        timeline = &*measurement.loudness;
        title = "LOUDNESS"; seriesName = "lufs_s_millilu"; minimum = -60'000; maximum = 0;
    }
    else if (binding == "dynamics" && measurement.dynamics)
    {
        timeline = &*measurement.dynamics;
        title = "CREST"; seriesName = "crest_millidb"; minimum = 0; maximum = 30'000;
    }
    else if (binding == "stereo" && measurement.stereo)
    {
        timeline = &*measurement.stereo;
        title = "STEREO"; seriesName = "correlation_milli"; minimum = -1'000; maximum = 1'000;
    }
    if (timeline == nullptr) return nullptr;
    const auto found = timeline->series.find (seriesName.toStdString());
    return found == timeline->series.end() ? nullptr : &found->second;
}

bool drawTimeline (juce::Graphics& g, juce::Rectangle<float> bounds,
                   const State& state, const juce::String& binding,
                   presentation::Context presentation, juce::Rectangle<float> window)
{
    juce::String title = binding == "dynamics" ? "CREST" : binding.toUpperCase();
    juce::String seriesName;
    double minimum = 0.0, maximum = 1.0;
    const NullableSeries* series = nullptr;
    if (state.detailedMeasurement)
        series = timelineSeries (*state.detailedMeasurement, binding, title, seriesName,
                                 minimum, maximum);
    auto area = chartArea (g, bounds, title, state.separateComparisons ? roleLetter (state.comparisonSlot) : "B", presentation, window);
    if (series == nullptr || std::none_of (series->begin(), series->end(),
        [] (const auto& value) { return value.has_value(); }))
    {
        unavailable (g, area, presentation);
        return false;
    }
    juce::Path path;
    bool started = false;
    for (size_t index = 0; index < series->size(); ++index)
    {
        if (! (*series)[index]) { started = false; continue; }
        const auto normalized = juce::jlimit (0.0, 1.0,
            (static_cast<double> (*(*series)[index]) - minimum) / (maximum - minimum));
        const auto point = juce::Point<float> {
            area.getX() + area.getWidth() * static_cast<float> (index)
                              / static_cast<float> (std::max<size_t> (1, series->size() - 1)),
            area.getBottom() - static_cast<float> (normalized) * area.getHeight(),
        };
        if (! started) { path.startNewSubPath (point); started = true; }
        else path.lineTo (point);
    }
    g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.88f));
    g.strokePath (path, juce::PathStrokeType (1.35f));
    return true;
}

bool drawTransient (juce::Graphics& g, juce::Rectangle<float> bounds, const State& state,
                    presentation::Context presentation, juce::Rectangle<float> window)
{
    auto area = chartArea (g, bounds, "TRANSIENT", state.separateComparisons ? roleLetter (state.comparisonSlot) : "B",
                           presentation, window);
    if (! state.detailedMeasurement || ! state.detailedMeasurement->transient
        || state.detailedMeasurement->transient->onsetStrengthQ15.empty())
    {
        unavailable (g, area, presentation);
        return false;
    }
    const auto& values = state.detailedMeasurement->transient->onsetStrengthQ15;
    juce::Path path;
    path.startNewSubPath (area.getX(), area.getBottom());
    for (size_t index = 0; index < values.size(); ++index)
    {
        const auto x = area.getX() + area.getWidth() * static_cast<float> (index)
                                  / static_cast<float> (std::max<size_t> (1, values.size() - 1));
        const auto y = area.getBottom() - area.getHeight()
            * static_cast<float> (values[index]) / 32'767.0f;
        path.lineTo (x, y);
    }
    g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.86f));
    g.strokePath (path, juce::PathStrokeType (1.2f));
    return true;
}

void paintOne (juce::Graphics& g, juce::Rectangle<float> area,
               const State& state, const juce::String& binding,
               presentation::Context presentation, juce::Rectangle<float> window)
{
    // C の画面の Dynamics・Loudness・Stereo・Waveform・Transient は A と C の範囲の帯（2026-10-04）。
    if (state.separateComparisons && state.comparisonSlot == 2 && rangeStripBinding (binding)
        && paintCueRangeStrips (g, area, state, binding, presentation, window))
        return;
    // Kirin OS の view_bindings に balance は無い（以前の BALANCE の絵は 2026-10-04 に外した）。
    if (binding == "spectrum_full") drawSpectrum (g, area, state, false, presentation, window);
    else if (binding == "spectrum_low") drawSpectrum (g, area, state, true, presentation, window);
    else if (binding == "waveform") drawWaveform (g, area, state, presentation, window);
    else if (binding == "transient") drawTransient (g, area, state, presentation, window);
    else drawTimeline (g, area, state, binding, presentation, window);
}

size_t visibleViewIndex (const State& state, presentation::Context context, size_t index)
{
    if (state.separateComparisons && state.comparisonSlot == 2 && state.checkDetailsOpen
        && context.density == observatory::Density::standard && ! state.viewBindings.empty())
        return static_cast<size_t> (juce::jlimit (0, static_cast<int> (std::min<size_t> (3, state.viewBindings.size())) - 1, state.checkChartIndex));
    return index;
}

size_t visibleViews (const State& state, presentation::Context context)
{
    const auto count = std::min<size_t> (3, state.viewBindings.size());
    return state.separateComparisons && state.comparisonSlot == 2 && (! state.checkDetailsOpen || context.density == observatory::Density::standard)
        ? std::min<size_t> (1, count) : count;
}

std::array<juce::Rectangle<float>, 3> visibleCells (juce::Rectangle<float> area, size_t count, const State& state)
{
    if (! state.separateComparisons || state.comparisonSlot != 2 || count < 2)
        return referenceVisualCells (area, static_cast<int> (count), state.presentationLayout);
    std::array<juce::Rectangle<float>, 3> cells {};
    constexpr float gap = 6.0f;
    cells[0] = area.removeFromTop ((area.getHeight() - gap) * 0.55f);
    area.removeFromTop (gap);
    if (count == 2) cells[1] = area;
    else { cells[1] = area.removeFromLeft ((area.getWidth() - gap) * 0.5f); area.removeFromLeft (gap); cells[2] = area; }
    return cells;
}
}

size_t referencePrimaryViewIndex (const State& state, presentation::Context context) noexcept
{
    return visibleViewIndex (state, context, 0);
}

std::array<juce::Rectangle<int>, 3> referenceAWindowAreas (juce::Rectangle<float> area, const State& state,
                                                           presentation::Context presentation)
{
    std::array<juce::Rectangle<int>, 3> areas {};
    if (! configuredReferenceViewsFit (area, state) || ! state.separateComparisons || state.comparisonSlot != 2 || ! state.cueKirin)
        return areas;
    const auto count = visibleViews (state, presentation);
    const auto cells = visibleCells (area, count, state);
    for (size_t index = 0; index < count; ++index)
    {
        const auto& binding = state.viewBindings[visibleViewIndex (state, presentation, index)];
        if (binding != "spectrum_full" && binding != "spectrum_low") continue;
        const juce::String heading = binding == "spectrum_low" ? "LOW FREQUENCY" : "SPECTRUM";
        areas[index] = referenceHeaderFirstCell (cells[index], heading, cueChartLegend (cells[index], heading, state, presentation),
                                                 presentation, AWindowControl::arrowWidth);
    }
    return areas;
}

bool configuredReferenceViewsFit (juce::Rectangle<float> area, const State& state) noexcept
{
    return ! state.viewBindings.empty() && area.getWidth() >= 120.0f && area.getHeight() >= 70.0f;
}

bool paintConfiguredReferenceViews (juce::Graphics& g, juce::Rectangle<float> area,
                                    const State& state, presentation::Context presentation)
{
    if (! configuredReferenceViewsFit (area, state))
        return false;
    const auto count = visibleViews (state, presentation);
    const auto cells = visibleCells (area, count, state);
    {
        const juce::Graphics::ScopedSaveState saved (g);
        juce::Path gaps;
        gaps.setUsingNonZeroWinding (false);
        gaps.addRectangle (area);
        for (size_t index = 0; index < count; ++index) gaps.addRectangle (cells[index]);
        g.reduceClipRegion (gaps);
        window_material::paintInterior (g, area, area);
    }
    for (size_t index = 0; index < count; ++index)
        paintOne (g, cells[index], state, state.viewBindings[visibleViewIndex (state, presentation, index)], presentation, area);
    return true;
}
}
