#pragma once

#include <algorithm>
#include <cmath>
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

// 差分の目盛の片側（LEVEL と TIME で同じ）。ふだんは ±12。出ている差の 5% より多く（3 点より多く）が超えた時だけ、
// ±24・±48 に広げる：線を端に張り付けて別の値に見せない。鳴り始めや余韻の 1〜2 点では動かさない。
class DeltaReach
{
    std::size_t measured {}, past12 {}, past24 {};
public:
    void take (double difference) noexcept
    {
        if (! std::isfinite (difference)) return;
        const auto size = std::abs (difference);
        ++measured; past12 += size > 12.0; past24 += size > 24.0;
    }
    double value() const noexcept
    {
        const auto many = [this] (std::size_t count) { return count > 3 && count * 20 > measured; };
        return many (past24) ? 48.0 : many (past12) ? 24.0 : 12.0;
    }
};

// POST の目盛の上端。直近の最大に合わせて 6 刻み。0 LUFS を超えた時だけ 0 より上へ伸ばす。
inline double loudnessTop (double highest, double over) noexcept
{
    if (over > 0.0) return std::min (24.0, std::ceil ((over + 1.0) / 6.0) * 6.0);
    return std::max (-18.0, std::min (0.0, std::ceil ((highest + 2.0) / 6.0) * 6.0));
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
                                    double sampleRate, int headerExtra = 0,
                                    const KirinMeterSession* deltaPost = nullptr);
// 超えの印（TP が −1 dBTP を超えた所）を押した時の区間。当たりは 24px、2 つが近い時は近い方。
std::optional<std::size_t> hitTestEvent (juce::Rectangle<int> area,
                                         const std::vector<KirinMeterHistoryEntry>&,
                                         juce::Point<float> position,
                                         double sampleRate, int headerExtra = 0);
// Only the comparison band selects an exact 400 ms chain point. Its endpoint need not coincide
// with an independently phased absolute 100 ms history endpoint.
std::optional<std::size_t> hitTestChain (juce::Rectangle<int> area,
                                        const KirinChainSnapshot&,
                                        const std::vector<KirinChainPoint>&,
                                        std::uint64_t axisEndObserved,
                                        juce::Point<float> position, int headerExtra = 0);

// The current-loudness label ("NOW  -14.2") is never narrower than its own text, so the value is
// never cut short at a large editor size.
float currentLabelWidth (const juce::String& text, bool inspection, presentation::Context);

// A shared 60-second LEVEL context plot. M is the only loudness path; sparse TP events use the
// right -1..+3 dBTP axis, and channel clip runs remain timestamped pips. Detailed M/S/TP history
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
            bool suppressLiveValue = false,
            int headerExtra = 0,
            bool stopped = false); // 再生が止まっている：NOW と言わず LAST と言う。
}
