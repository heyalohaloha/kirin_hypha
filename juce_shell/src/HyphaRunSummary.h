#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <juce_graphics/juce_graphics.h>

#include "HyphaPresentationContext.h"
#include "kirin_hypha_ffi.h"
#include "kirin_hypha_navigation_snapshot_ffi.h"
#include "kirin_hypha_time_snapshot_ffi.h"

namespace hypha::run_summary
{
constexpr std::size_t maximumCachedRuns = 64u;

struct Range
{
    bool available = false;
    double minimum = 0.0;
    double maximum = 0.0;
    double mean = 0.0;
};

struct Summary
{
    /// Which measurement span this run belongs to. generation and runId both restart at 1 for a
    /// new engine, so without this the first rows of a new span read as a continuation of the old
    /// one, and two measurements made under different layouts or rates merge into one run (D-12).
    std::uint64_t measurementEpoch = 0;
    std::uint64_t generation = 0;
    std::uint64_t runId = 0;
    std::uint64_t firstObservedFrames = 0;
    std::uint64_t lastObservedFrames = 0;
    std::uint64_t observationCount = 0;
    std::array<std::uint64_t, KIRIN_MAX_CHANNELS> clipEvents {};
    Range momentary;
    Range shortTerm;
    Range correlation;
    Range psr;
    bool truePeakAvailable = false;
    double maximumTruePeak = 0.0;
};

struct Result
{
    bool exactTimeline = false;
    std::vector<Summary> runs;

    bool available() const noexcept { return ! runs.empty(); }
};

// Consumes one already-selected TIME resolution. Unknown-clock observations remain one natural
// run, while exactTimeline is asserted only when every observation has a valid DAW sample span.
Result summarize (const std::vector<KirinMeterHistoryEntry>& history);
Result summarizeTyped (const std::vector<KirinTimeHistoryEntryV2>& history);

int visibleRowCount (int width) noexcept;
double durationSeconds (const Summary&, double sampleRate) noexcept;

// The shipping TIME window frames its filled glass before labels and retained run facts.
void paint (juce::Graphics&, juce::Rectangle<int>, const Result&, double sampleRate,
            presentation::Context, const KirinMeterSession* meter = nullptr,
            bool mainWindow = false);
}
