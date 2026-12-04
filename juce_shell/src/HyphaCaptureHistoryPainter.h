#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include <juce_graphics/juce_graphics.h>

#include "HyphaPresentationContext.h"
#include "kirin_hypha_ffi.h"
#include "kirin_hypha_chain_observation.h"

namespace hypha::chain_action { class GeometryCache; }

namespace hypha::capture_history
{
constexpr double absoluteLoudnessMinimum = -36.0;
constexpr double absoluteLoudnessMaximum = 0.0;
constexpr double deltaLoudnessMinimum = -12.0;
constexpr double deltaLoudnessMaximum = 12.0;

constexpr double normalizedLoudness (double value, bool delta) noexcept
{
    const auto minimum = delta ? deltaLoudnessMinimum : absoluteLoudnessMinimum;
    const auto maximum = delta ? deltaLoudnessMaximum : absoluteLoudnessMaximum;
    const auto normalized = (value - minimum) / (maximum - minimum);
    return normalized < 0.0 ? 0.0 : normalized > 1.0 ? 1.0 : normalized;
}

struct TruePeakSummary
{
    bool available = false;
    double windowMaximumDbtp = 0.0;
    double secondsBeforeEnd = 0.0;
    std::size_t windowMaximumIndex = 0;
    std::vector<std::size_t> eventIndices;
};

// Removes observations newer than the already displayed parent frame. This lets a user-triggered
// history poll enrich Capture without mixing a later audio callback into the frozen UI fact.
void retainThrough (std::vector<KirinMeterHistoryEntry>&, std::uint64_t observedFrames);

// One maximum for each contiguous excursion above the shared TP emphasis threshold. The visible
// window maximum is not promoted to a stem when it stays at or below that threshold.
// `true_peak.max` retains a short transient instead of replacing it with a bucket mean; periodic
// local maxima are deliberately not promoted to visual events.
TruePeakSummary analyseTruePeak (const std::vector<KirinMeterHistoryEntry>&,
                                 double sampleRate);

// Returns a nearby measured entry while the pointer is inside the shared loudness / TP plot.
// Header, padding, and unmeasured portions of the fixed 60-second window return no observation.
std::optional<std::size_t> hitTest (juce::Rectangle<int> area,
                                    const std::vector<KirinMeterHistoryEntry>&,
                                    juce::Point<float> position,
                                    double sampleRate);
// Only the comparison band selects an exact 400 ms chain point. Its endpoint need not coincide
// with an independently phased absolute 100 ms history endpoint.
std::optional<std::size_t> hitTestChain (juce::Rectangle<int> area,
                                        const KirinChainSnapshot&,
                                        const std::vector<KirinChainPoint>&,
                                        std::uint64_t axisEndObserved,
                                        juce::Point<float> position);

// The current-loudness label ("NOW  -14.2") is never narrower than its own text, so the value is
// never cut short at a large editor size.
float currentLabelWidth (const juce::String& text, bool inspection, presentation::Context);

// A shared 60-second LEVEL context plot. M is the only loudness path; sparse TP events use the
// right +6..-24 dBTP axis, and channel clip runs remain timestamped pips. Detailed M/S/TP history
// belongs to TIME, so LEVEL does not duplicate its secondary S path.
void paint (juce::Graphics&,
            juce::Rectangle<int>,
            const std::vector<KirinMeterHistoryEntry>&,
            bool delta,
            double sampleRate,
            presentation::Context,
            std::optional<std::size_t> hoveredIndex = std::nullopt,
            juce::String contextFact = {},
            const KirinMeterSession* meter = nullptr,
            const KirinChainSnapshot* chain = nullptr,
            const std::vector<KirinChainPoint>* chainPoints = nullptr,
            chain_action::GeometryCache* chainCache = nullptr,
            const KirinChainPoint* selectedChain = nullptr,
            bool suppressLiveValue = false);
}
