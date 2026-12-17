#include "HyphaRunSummary.h"

#include "HyphaChannelClipText.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace hypha::run_summary
{
namespace
{
struct WeightedRange
{
    bool available = false;
    double minimum = 0.0;
    double maximum = 0.0;
    long double weightedSum = 0.0;
    std::uint64_t weight = 0;

    void add (const KirinMeterHistoryRange& value, std::uint64_t observations)
    {
        if (! std::isfinite (value.min) || ! std::isfinite (value.max)
            || ! std::isfinite (value.mean) || value.min > value.max || observations == 0)
            return;
        // A previously reduced block can already have rounded a constant
        // mean just outside its bounds. Reject real inconsistencies, not ULPs.
        const auto boundedMean = std::clamp (value.mean, value.min, value.max);
        const auto scale = std::max ({ 1.0, std::abs (value.min), std::abs (value.max) });
        if (std::abs (value.mean - boundedMean) > 32 * std::numeric_limits<double>::epsilon() * scale)
            return;
        minimum = available ? std::min (minimum, value.min) : value.min;
        maximum = available ? std::max (maximum, value.max) : value.max;
        weightedSum += static_cast<long double> (boundedMean)
                     * static_cast<long double> (observations);
        weight += observations;
        available = true;
    }

    Range finish() const noexcept
    {
        return { available, minimum, maximum,
                 available && weight > 0
                    ? std::clamp (static_cast<double> (weightedSum / static_cast<long double> (weight)),
                                  minimum, maximum)
                    : 0.0 };
    }
};

struct Accumulator
{
    Summary summary;
    WeightedRange momentary;
    WeightedRange shortTerm;
    WeightedRange correlation;
    WeightedRange psr;

    explicit Accumulator (const KirinMeterHistoryEntry& entry, const std::uint16_t* validCounts = nullptr)
    {
        summary.measurementEpoch = entry.measurement_epoch;
        summary.generation = entry.generation;
        summary.runId = entry.run_id;
        summary.firstObservedFrames = entry.first_observed_frames;
        add (entry, validCounts);
    }

    void add (const KirinMeterHistoryEntry& entry, const std::uint16_t* validCounts)
    {
        summary.lastObservedFrames = entry.last_observed_frames;
        const auto observations = static_cast<std::uint64_t> (entry.observation_count);
        summary.observationCount += observations;
        for (std::size_t channel = 0; channel < summary.clipEvents.size(); ++channel)
            summary.clipEvents[channel] += entry.clip_event_count[channel];
        const auto weight = [&] (std::size_t field)
        { return validCounts == nullptr ? observations : static_cast<std::uint64_t> (validCounts[field]); };
        momentary.add (entry.lufs_m, weight (0));
        shortTerm.add (entry.lufs_s, weight (1));
        correlation.add (entry.correlation, weight (3));
        psr.add (entry.psr, weight (4));
        if (std::isfinite (entry.true_peak.max))
        {
            summary.maximumTruePeak = summary.truePeakAvailable
                ? std::max (summary.maximumTruePeak, entry.true_peak.max)
                : entry.true_peak.max;
            summary.truePeakAvailable = true;
        }
    }

    Summary finish()
    {
        summary.momentary = momentary.finish();
        summary.shortTerm = shortTerm.finish();
        summary.correlation = correlation.finish();
        summary.psr = psr.finish();
        return summary;
    }
};

bool sameRun (const KirinMeterHistoryEntry& entry, const Accumulator& run) noexcept
{
    return entry.measurement_epoch == run.summary.measurementEpoch
        && entry.generation == run.summary.generation && entry.run_id == run.summary.runId;
}

juce::String number (double value, int decimals = 1)
{
    return std::isfinite (value) ? juce::String (value, decimals) : juce::String ("---");
}

juce::String durationText (const Summary& run, double sampleRate)
{
    const auto seconds = durationSeconds (run, sampleRate);
    if (! std::isfinite (seconds))
        return "--:--";
    const auto whole = juce::jmax (0, static_cast<int> (std::floor (seconds)));
    return juce::String (whole / 60).paddedLeft ('0', 2) + ":"
         + juce::String (whole % 60).paddedLeft ('0', 2);
}

// A wide row's columns, shared by the rows and the labels above them.
struct Columns
{
    juce::Rectangle<int> identity, duration, loudness, peak, clips;
};

// Wide enough for three-digit counts on every channel in the readout face, which grows with the
// editor: a fixed 88 px cut "CLIP L0 R0" at 300%.
int clipsWidth (const KirinMeterSession* meter, presentation::Context presentation)
{
    juce::String widest ("CLIP");
    for (std::size_t channel = 0; channel < channel_clip::count (meter); ++channel)
        widest += " " + juce::String (channel_clip::role (meter, channel)) + "000";
    const auto font = monoFont (presentation, typography::TextRole::readout,
                                typography::Composition::information);
    return juce::jmax (88, juce::roundToInt (std::ceil (text_style::shownWidth (font, widest))) + 6);
}

Columns columnsOf (juce::Rectangle<int> row, const KirinMeterSession* meter,
                   presentation::Context presentation)
{
    Columns columns;
    columns.identity = row.removeFromLeft (92);
    columns.duration = row.removeFromLeft (62);
    columns.clips = row.removeFromRight (juce::jmin (row.getWidth() / 3, clipsWidth (meter, presentation)));
    columns.peak = row.removeFromRight (106);
    columns.loudness = row;
    return columns;
}

void paintRow (juce::Graphics& g, juce::Rectangle<int> row, const Summary& run,
               double sampleRate, bool latest, bool expanded,
               presentation::Context presentation, const KirinMeterSession* meter)
{
    g.setColour ((latest ? COL_LED_BLUE : COL_MUTED).withAlpha (latest ? 0.15f : 0.08f));
    g.fillRoundedRectangle (row.toFloat(), 3.0f);
    g.setColour (COL_MUTED.withAlpha (0.24f));
    g.drawHorizontalLine (row.getBottom() - 1, static_cast<float> (row.getX()),
                          static_cast<float> (row.getRight()));

    if (! expanded)
    {
        auto upper = row.removeFromTop (juce::jmax (18, row.getHeight() / 2));
        auto identity = upper.removeFromLeft (juce::jmin (94, upper.getWidth() / 2)).reduced (5, 0);
        g.setColour (latest ? COL_LED_BLUE : COL_NORMAL);
        g.setFont (monoFont (presentation, typography::TextRole::readout,
                             typography::Composition::information));
        text_style::draw (g, "RUN " + juce::String (run.runId)
                          + (latest ? " *" : ""), identity, presentation,
                          typography::TextRole::readout, juce::Justification::centredLeft,
                          1, typography::Composition::information);
        auto clips = upper.removeFromRight (meter != nullptr && meter->channels > 2u ? 132 : 70)
                          .reduced (3, 0);
        g.setColour ((channel_clip::total (run.clipEvents, meter) > 0 ? COL_SPECTRUM_POST : COL_MUTED)
                         .withAlpha (0.90f));
        text_style::draw (g, channel_clip::text (run.clipEvents, meter, true), clips, presentation,
                          typography::TextRole::readout, juce::Justification::centredRight,
                          1, typography::Composition::information);
        g.setColour (COL_MUTED.brighter (0.22f));
        text_style::drawText (g, durationText (run, sampleRate), upper.reduced (3, 0),
                    juce::Justification::centredRight);

        auto peak = row.removeFromRight (84).reduced (3, 0);
        g.setColour (COL_FLORA_BR.withAlpha (0.92f));
        text_style::draw (g, "TP " + (run.truePeakAvailable
                            ? number (run.maximumTruePeak) : juce::String ("---")), peak,
                          presentation, typography::TextRole::readout,
                          juce::Justification::centredRight, 1,
                          typography::Composition::information);
        const auto loudness = run.momentary.available
            ? "M " + number (run.momentary.minimum) + ".." + number (run.momentary.maximum)
            : juce::String ("M ---");
        g.setColour (COL_SPECTRUM_POST.withAlpha (0.95f));
        text_style::draw (g, loudness, row.reduced (5, 0), presentation,
                          typography::TextRole::readout, juce::Justification::centredLeft,
                          1, typography::Composition::information);
        return;
    }

    const auto columns = columnsOf (row, meter, presentation);
    auto identity = columns.identity.reduced (5, 0);
    g.setColour (latest ? COL_LED_BLUE : COL_NORMAL);
    g.setFont (monoFont (presentation, typography::TextRole::readout,
                         typography::Composition::information));
    text_style::draw (g, "RUN " + juce::String (run.runId)
                      + (latest ? " *" : ""), identity, presentation,
                      typography::TextRole::readout, juce::Justification::centredLeft,
                      1, typography::Composition::information);

    auto duration = columns.duration.reduced (3, 0);
    g.setColour (COL_MUTED.brighter (0.22f));
    text_style::drawText (g, durationText (run, sampleRate), duration, juce::Justification::centredLeft);

    const auto clipText = channel_clip::text (run.clipEvents, meter, false);
    auto clips = columns.clips.reduced (3, 0);
    g.setColour ((channel_clip::total (run.clipEvents, meter) > 0 ? COL_SPECTRUM_POST : COL_MUTED)
                     .withAlpha (0.90f));
    text_style::draw (g, clipText, clips, presentation, typography::TextRole::readout,
                      juce::Justification::centredRight, 1,
                      typography::Composition::information);

    auto peak = columns.peak.reduced (3, 0);
    g.setColour (COL_FLORA_BR.withAlpha (0.92f));
    text_style::draw (g, "TP " + (run.truePeakAvailable
                        ? number (run.maximumTruePeak) : juce::String ("---")), peak,
                      presentation, typography::TextRole::readout,
                      juce::Justification::centredRight, 1,
                      typography::Composition::information);

    const auto loudness = run.momentary.available
        ? "M " + number (run.momentary.minimum) + ".." + number (run.momentary.maximum)
        : juce::String ("M ---");
    g.setColour (COL_SPECTRUM_POST.withAlpha (0.95f));
    text_style::draw (g, loudness, columns.loudness.reduced (3, 0), presentation,
                      typography::TextRole::readout, juce::Justification::centredLeft,
                      1, typography::Composition::information);
}

// What a row is, and over wide rows what each column holds: without them the page reads as code.
void paintLegend (juce::Graphics& g, juce::Rectangle<int>& area, bool expanded, int rows,
                  presentation::Context presentation, const KirinMeterSession* meter)
{
    const auto line = juce::roundToInt (std::ceil (typography::resolve (
        presentation, typography::TextRole::status, typography::Composition::information).lineHeight));
    const auto rowMinimum = expanded ? 20 : 36;
    if (area.getHeight() < line + rows * rowMinimum)
        return;
    g.setColour (COL_TEXT_SECONDARY);
    g.setFont (labelFont (presentation, typography::TextRole::status,
                          typography::Composition::information));
    text_style::drawEllipsized (g, "One row per playback, from play to stop",
                                area.removeFromTop (line), juce::Justification::centredLeft);
    if (! expanded || area.getHeight() < line + rows * rowMinimum)
        return;
    const auto labels = columnsOf (area.removeFromTop (line), meter, presentation);
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (presentation, typography::TextRole::metricLabel,
                          typography::Composition::information));
    text_style::drawText (g, "RUN", labels.identity.reduced (5, 0), juce::Justification::centredLeft);
    text_style::drawText (g, "LENGTH", labels.duration.reduced (3, 0), juce::Justification::centredLeft);
    text_style::drawText (g, "M RANGE  LUFS", labels.loudness.reduced (3, 0),
                          juce::Justification::centredLeft);
    text_style::drawText (g, "TP MAX  dBTP", labels.peak.reduced (3, 0),
                          juce::Justification::centredRight);
    text_style::drawText (g, "CLIPS", labels.clips.reduced (3, 0), juce::Justification::centredRight);
}
}

double durationSeconds (const Summary& run, double sampleRate) noexcept
{
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0
        || run.lastObservedFrames < run.firstObservedFrames)
        return std::numeric_limits<double>::quiet_NaN();
    // History positions are cumulative 10 Hz observation endpoints, not inclusive sample bounds.
    // Add the first 100 ms observation that endpoint subtraction alone would omit.
    return (static_cast<double> (run.lastObservedFrames - run.firstObservedFrames)
            + sampleRate / 10.0) / sampleRate;
}

static Result summarizeWithCounts (const std::vector<KirinMeterHistoryEntry>& history,
                                   const std::vector<KirinTimeHistoryEntryV2>* typed)
{
    Result result;
    if (history.empty()) return result;
    const auto resolution = history.front().resolution;
    constexpr auto unavailable = std::numeric_limits<std::int64_t>::min();
    bool allExact = true;
    for (const auto& entry : history)
    {
        if (entry.resolution != resolution || entry.run_id == 0
            || entry.observation_count == 0)
            return result;
        const auto firstKnown = entry.first_timeline_endpoint_samples != unavailable;
        const auto lastKnown = entry.last_timeline_endpoint_samples != unavailable;
        if (firstKnown != lastKnown
            || (firstKnown
                && entry.last_timeline_endpoint_samples
                    < entry.first_timeline_endpoint_samples))
            return result;
        allExact = allExact && firstKnown;
    }

    const auto counts = [typed] (std::size_t i) -> const std::uint16_t*
    { return typed == nullptr ? nullptr : std::data ((*typed)[i].valid_count); };
    Accumulator current (history.front(), counts (0));
    auto previousEnd = history.front().last_timeline_endpoint_samples;
    for (std::size_t index = 1; index < history.size(); ++index)
    {
        const auto& entry = history[index];
        if (! sameRun (entry, current))
        {
            result.runs.push_back (current.finish());
            current = Accumulator (entry, counts (index));
        }
        else
        {
            if (entry.first_timeline_endpoint_samples != unavailable
                && previousEnd != unavailable
                && entry.first_timeline_endpoint_samples < previousEnd)
                return {};
            current.add (entry, counts (index));
        }
        previousEnd = entry.last_timeline_endpoint_samples;
    }
    result.runs.push_back (current.finish());
    if (result.runs.size() > maximumCachedRuns)
        result.runs.erase (result.runs.begin(),
                           result.runs.end() - static_cast<std::ptrdiff_t> (maximumCachedRuns));
    result.exactTimeline = allExact && ! result.runs.empty();
    return result;
}

Result summarize (const std::vector<KirinMeterHistoryEntry>& history)
{
    return summarizeWithCounts (history, nullptr);
}

Result summarizeTyped (const std::vector<KirinTimeHistoryEntryV2>& history)
{
    std::vector<KirinMeterHistoryEntry> normalized;
    normalized.reserve (history.size());
    for (const auto& entry : history)
    {
        if (std::any_of (std::begin (entry.valid_count), std::end (entry.valid_count),
                        [&] (auto n) { return n > entry.total_count; }))
            return {};
        KirinMeterHistoryEntry row {};
        row.measurement_epoch = entry.epoch; row.generation = entry.generation; row.run_id = entry.run;
        row.first_observed_frames = entry.first_observed; row.last_observed_frames = entry.last_observed;
        row.first_timeline_endpoint_samples = entry.first_endpoint; row.last_timeline_endpoint_samples = entry.last_endpoint;
        row.observation_count = entry.total_count; row.resolution = entry.resolution;
        std::copy (std::begin (entry.clip_events), std::end (entry.clip_events), std::begin (row.clip_event_count));
        const auto range = [&] (std::size_t i) -> KirinMeterHistoryRange
        {
            if (entry.valid_count[i] == 0)
            {
                const auto missing = std::numeric_limits<double>::quiet_NaN();
                return { missing, missing, missing };
            }
            return { entry.ranges[i].min, entry.ranges[i].max, entry.ranges[i].mean };
        };
        row.lufs_m = range (0); row.lufs_s = range (1); row.true_peak = range (2);
        row.correlation = range (3); row.psr = range (4);
        normalized.push_back (row);
    }
    return summarizeWithCounts (normalized, &history);
}

int visibleRowCount (int width) noexcept
{
    return width <= 450 ? 1 : width < 820 ? 3 : 6;
}

void paint (juce::Graphics& g, juce::Rectangle<int> area, const Result& result,
            double sampleRate, presentation::Context presentation,
            const KirinMeterSession* meter, bool mainWindow)
{
    surface_material::paintPanel (g, area.toFloat(), 0.78f);
    if (mainWindow) main_frame::paint (g, area.toFloat());
    area.reduce (8, 6);
    auto heading = area.removeFromTop (juce::jlimit (18, 28, area.getHeight() / 7));
    g.setFont (monoFont (presentation, typography::TextRole::sectionTitle,
                         typography::Composition::information));
    g.setColour (COL_NORMAL);
    text_style::drawText (g, result.exactTimeline ? "RUNS IN VIEW" : "SESSION RUN", heading,
                juce::Justification::centredLeft);
    g.setColour (COL_MUTED);
    text_style::drawText (g, "* LATEST / POST", heading, juce::Justification::centredRight);
    if (result.runs.empty())
    {
        g.setFont (monoFont (presentation, typography::TextRole::status,
                             typography::Composition::information));
        text_style::draw (g, "Play audio to collect run facts in this history range", area,
                          presentation, typography::TextRole::status,
                          juce::Justification::centred, 2,
                          typography::Composition::information);
        return;
    }

    const auto rows = juce::jmin (visibleRowCount (area.getWidth()),
                                  static_cast<int> (result.runs.size()));
    paintLegend (g, area, area.getWidth() >= 520, rows, presentation, meter);
    // A few runs keep rows of reading height at the top instead of stretching over the page.
    const auto line = typography::resolve (presentation, typography::TextRole::readout,
                                           typography::Composition::information).lineHeight;
    const auto tallest = juce::roundToInt (area.getWidth() >= 520 ? line * 2.4f : line * 2.0f + 12.0f);
    const auto rowHeight = juce::jlimit (20, juce::jmax (20, tallest),
                                         area.getHeight() / juce::jmax (1, rows));
    const auto first = result.runs.size() - static_cast<std::size_t> (rows);
    for (int index = 0; index < rows; ++index)
    {
        auto row = area.removeFromTop (juce::jmin (rowHeight, area.getHeight()));
        paintRow (g, row, result.runs[first + static_cast<std::size_t> (index)], sampleRate,
                  index + 1 == rows, row.getWidth() >= 520, presentation, meter);
    }
}
}
