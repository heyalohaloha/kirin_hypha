#pragma once

#include "LiveCompareBlockClock.h"
#include "LiveCompareClock.h"
#include "ReaperTiming.h"
#include "ReaperLoopEntry.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace hypha::live_compare
{
enum class LoopEntryKind : std::uint8_t { none, linear, contentClock, presentationLatency, boundedEngine,
                                        reaperBound, logicPresentation };
enum class LoopEntryFailure : std::uint8_t
{ none, observingCycle, clockUnavailable, loopTooShort, reaperFirstCycle, reaperDelayUnverified };

struct LoopEntryCandidate
{
    std::int64_t k = 0;
    LoopEntryKind kind = LoopEntryKind::none;
    LoopEntryFailure failure = LoopEntryFailure::clockUnavailable;
    bool valid = false;
};

inline std::int64_t positiveModulo (std::int64_t value, std::int64_t modulus) noexcept
{
    if (modulus <= 0) return 0;
    const auto remainder = value % modulus;
    return remainder < 0 ? remainder + modulus : remainder;
}

inline bool checkedAddProduct (std::int64_t base, std::int64_t factor,
                               std::int64_t multiplicand, std::int64_t& result) noexcept
{
    if (multiplicand <= 0) return false;
    constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
    constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
    if ((factor > 0 && factor > maximum / multiplicand)
        || (factor < 0 && factor < minimum / multiplicand)) return false;
    const auto product = factor * multiplicand;
    if ((product > 0 && base > maximum - product)
        || (product < 0 && base < minimum - product)) return false;
    result = base + product;
    return true;
}

inline bool loopAddressIsCurrent (const LoopAnchor& anchor, const BlockClock& pre,
                                  const BlockClock& post, std::int64_t k,
                                  double rate, std::int64_t capacity) noexcept
{
    if (capacity <= 0 || pre.frames <= 0 || post.frames <= 0) return false;
    if ((cubaseCycleClock (pre) || cubaseCycleClock (post)) && (k != 0 || !cubaseCyclePair (pre, post))) return false;
    if (logicRender (post))
        return k == 0 && logicRenderPair (pre, post) && post.clock >= anchor.runStart
            && static_cast<std::int64_t> (pre.outputPresentationSamples - post.outputPresentationSamples)
                + pre.frames <= capacity;
    if (reaperRuntimeAge (pre, post) > 0)
    {
        std::int64_t address = 0, expected = 0;
        return reaperProvenAddress (anchor, pre, post, rate, capacity, address)
            && checkedClockSubtract (post.clock, k, expected) && address == expected;
    }
    if ((k < 0 && post.clock > std::numeric_limits<std::int64_t>::max() + k)
        || (k > 0 && post.clock < std::numeric_limits<std::int64_t>::min() + k)
        || pre.clock > std::numeric_limits<std::int64_t>::max() - pre.frames) return false;
    const auto start = post.clock - k;
    const auto end = pre.clock + pre.frames;
    if (start > std::numeric_limits<std::int64_t>::max() - post.frames
        || start < anchor.runStart || start > end
        || (start < 0 && end > std::numeric_limits<std::int64_t>::max() + start)
        || start + post.frames > end || end - start > capacity)
        return false;
    auto verified = post;
    return corroborateLoop (anchor, post, start, rate, verified, &pre);
}

inline LoopEntryCandidate initialLoopCandidate (const LoopAnchor& anchor,
                                                const BlockClock& pre,
                                                const BlockClock& post,
                                                std::int64_t postLoopSamples,
                                                double rate,
                                                std::int64_t capacity,
                                                const std::int64_t* heldK = nullptr) noexcept
{
    if (logicRender (post))
    {
        const bool current = loopAddressIsCurrent (anchor, pre, post, 0, rate, capacity);
        return { 0, LoopEntryKind::logicPresentation,
            current ? LoopEntryFailure::none : LoopEntryFailure::clockUnavailable, current };
    }
    // Wrapper clocks have different origins and lifetimes. Once both sides expose explicit but
    // different bases, another lap cannot turn them into a common content clock. Fail before the
    // cycle-observation wait so a VST3/AU pair never promises automatic progress indefinitely.
    const auto pluginFrames = static_cast<std::uint8_t> (ClockBasis::pluginFrames);
    if (pre.clockBasis != pluginFrames && post.clockBasis != pluginFrames
        && pre.clockBasis != post.clockBasis)
        return { 0, LoopEntryKind::none, LoopEntryFailure::clockUnavailable, false };

    const bool common = pre.clockAuthority != 0 && pre.clockAuthority == post.clockAuthority
        && pre.clockBasis == post.clockBasis;
    if (common && pre.clockBasis == static_cast<std::uint8_t> (ClockBasis::vst3Continuous)
        && (pre.clockAuthority == static_cast<std::uint8_t> (ClockAuthority::certifiedContent)
            || cubaseCycleClock (pre)))
    {
        const bool current = loopAddressIsCurrent (anchor, pre, post, 0, rate, capacity);
        const auto failure = cubaseCycleClock (pre) && !cubaseCyclePair (pre, post)
            ? LoopEntryFailure::clockUnavailable : LoopEntryFailure::observingCycle;
        return { 0, LoopEntryKind::contentClock,
                 current ? LoopEntryFailure::none : failure, current };
    }

    if (common && reaperProcessing (post))
    {
        if (reaperRuntimeAge (pre, post) > 0)
        {
            std::int64_t address = 0, candidate = 0;
            const auto upper = reaperRuntimeAge (pre, post);
            if (capacity <= upper || (anchor.loopSamples != 0 && std::abs (anchor.loopSamples) <= upper))
                return { 0, LoopEntryKind::none, LoopEntryFailure::loopTooShort, false };
            if (heldK != nullptr && reaperHeldAddress (anchor, pre, post, rate, capacity, *heldK))
                return { *heldK, LoopEntryKind::reaperBound, LoopEntryFailure::none, true };
            const bool current = reaperWindowAddress (anchor, pre, post, rate, capacity, address)
                && checkedClockSubtract (post.clock, address, candidate);
            return { candidate, LoopEntryKind::reaperBound,
                current ? LoopEntryFailure::none : LoopEntryFailure::observingCycle, current };
        }
        if (!anchor.loopKnown || anchor.loopSamples == 0 || postLoopSamples == 0)
            return { 0, LoopEntryKind::none, LoopEntryFailure::reaperFirstCycle, false };
        if (!lapsAgree (postLoopSamples, anchor.loopSamples)) return {};
        if (std::abs (postLoopSamples) <= ReaperTimingLimits::age || capacity <= ReaperTimingLimits::age)
            return { 0, LoopEntryKind::none, LoopEntryFailure::loopTooShort, false };
        // No RT-bound host PDC proof exists yet. A modulo candidate below the experimental
        // envelope cannot exclude an actual delay of that candidate plus one whole lap.
        return { 0, LoopEntryKind::none, LoopEntryFailure::reaperDelayUnverified, false };
    }
    if (! anchor.loopKnown || anchor.loopSamples == 0 || postLoopSamples == 0)
        return { 0, LoopEntryKind::none, LoopEntryFailure::observingCycle, false };
    if (! lapsAgree (postLoopSamples, anchor.loopSamples)) return {};
    // Laps of two lengths are no modulus. Inside one lap the two origins still name the distance exactly.
    const bool exactLaps = postLoopSamples > 0 && anchor.loopSamples > 0;
    const auto loopSamples = std::abs (anchor.loopSamples);
    std::int64_t postOrigin = 0, preOrigin = 0, base = 0;
    // Between two host reports PRE's named position is no observation; its reported anchor is the
    // same origin up to whole laps, which the modulo below removes. Laps of two lengths are not removed: the position
    // named in the same lap is taken, off by one sample at most in the one report's length that holds a wrap.
    const bool fromAnchor = pre.positionInterpolated && exactLaps;
    if (! checkedClockSubtract (post.clock, post.project, postOrigin)
        || ! checkedClockSubtract (fromAnchor ? anchor.clock : pre.clock, fromAnchor ? anchor.project : pre.project, preOrigin)
        || ! checkedClockSubtract (postOrigin, preOrigin, base)) return {};

    if (common && pre.clockBasis == static_cast<std::uint8_t> (ClockBasis::aaxEngine)
        && pre.clockAuthority == static_cast<std::uint8_t> (ClockAuthority::boundedAaxEngine))
    {
        const auto bound = std::min (pre.maximumDelaySamples, post.maximumDelaySamples);
        if (bound == 0) return {};
        if (loopSamples <= static_cast<std::int64_t> (bound))
            return { 0, LoopEntryKind::boundedEngine, LoopEntryFailure::loopTooShort, false };
        // Between laps of two lengths only the same lap names the distance: it is the difference itself, with its sign.
        auto candidate = exactLaps || base >= 0 ? positiveModulo (base, loopSamples) : base;
        if (! exactLaps && candidate != base) return { 0, LoopEntryKind::none, LoopEntryFailure::observingCycle, false };
        std::int64_t preEnd = 0, postEnd = 0, lead = 0;
        if (! checkedClockAdd (pre.clock, pre.frames, preEnd) || ! checkedClockAdd (post.clock, post.frames, postEnd)
            || ! checkedClockSubtract (preEnd, postEnd, lead)) return {};
        if (candidate < 0)
        {
            // As below, with either length: the lap above must be outside the bound, the lap before outside PRE's lead.
            if (candidate + loopSamples - 1 <= static_cast<std::int64_t> (bound))
                return { 0, LoopEntryKind::none, LoopEntryFailure::observingCycle, false };
            if (lead < -candidate || lead + candidate >= loopSamples - 1) return {};
            const bool named = loopAddressIsCurrent (anchor, pre, post, candidate, rate, capacity);
            return { candidate, LoopEntryKind::boundedEngine,
                     named ? LoopEntryFailure::none : LoopEntryFailure::observingCycle, named };
        }
        if (candidate <= static_cast<std::int64_t> (bound) && loopSamples - (exactLaps ? 0 : 1) - candidate <= lead)
            return { 0, LoopEntryKind::boundedEngine, LoopEntryFailure::loopTooShort, false };
        if (candidate > static_cast<std::int64_t> (bound))
        {
            // The positive residue is outside the compensation bound. PRE's written range bounds
            // negative K: PRE ahead of POST on the DAE clock. The preceding lap must fit inside PRE's
            // lead, and one more lap must not: otherwise two written addresses would fit.
            if (! exactLaps) return { 0, LoopEntryKind::none, LoopEntryFailure::observingCycle, false };
            const auto advance = loopSamples - candidate;
            if (lead < advance || lead - advance >= loopSamples) return {};
            candidate -= loopSamples;
        }
        const bool current = loopAddressIsCurrent (anchor, pre, post, candidate, rate, capacity);
        return { candidate, LoopEntryKind::boundedEngine,
                 current ? LoopEntryFailure::none : LoopEntryFailure::observingCycle, current };
    }

    const bool presentation = pre.clockBasis == static_cast<std::uint8_t> (ClockBasis::audioUnitRender)
        && post.clockBasis == static_cast<std::uint8_t> (ClockBasis::audioUnitRender)
        && pre.presentationSource != 0
        && pre.presentationSource == post.presentationSource
        && pre.outputPresentationValid && post.outputPresentationValid
        && pre.outputPresentationSamples > post.outputPresentationSamples;
    if (! presentation) return {};
    const auto delay = static_cast<std::int64_t> (pre.outputPresentationSamples
                                                   - post.outputPresentationSamples);
    const auto skew = static_cast<std::int64_t> (pre.frames) + post.frames;
    if (delay <= 0 || loopSamples <= delay + 2 * skew || delay + skew >= capacity)
        return { 0, LoopEntryKind::presentationLatency, LoopEntryFailure::loopTooShort, false };

    std::int64_t preEnd = 0, postAtBase = 0, ageAtBase = 0, targetAge = 0, ageDelta = 0;
    if (! checkedClockAdd (pre.clock, pre.frames, preEnd)
        || ! checkedClockSubtract (post.clock, base, postAtBase)
        || ! checkedClockSubtract (preEnd, postAtBase, ageAtBase)
        || ! checkedClockAdd (delay, pre.frames, targetAge)
        || ! checkedClockSubtract (targetAge, ageAtBase, ageDelta)) return {};
    auto laps = ageDelta / loopSamples;
    const auto remainder = ageDelta % loopSamples;
    const auto half = loopSamples / 2 + loopSamples % 2;
    if (remainder >= half) ++laps;
    else if (remainder <= -half) --laps;
    if (! exactLaps && laps != 0)
        return { 0, LoopEntryKind::none, LoopEntryFailure::observingCycle, false };
    std::int64_t candidate = 0;
    if (! checkedAddProduct (base, laps, loopSamples, candidate)) return {};
    std::int64_t postAtCandidate = 0, age = 0, error = 0;
    if (! checkedClockSubtract (post.clock, candidate, postAtCandidate)
        || ! checkedClockSubtract (preEnd, postAtCandidate, age)
        || ! checkedClockSubtract (age, targetAge, error)
        || error > skew || error < -skew) return {};
    const bool current = loopAddressIsCurrent (anchor, pre, post, candidate, rate, capacity);
    return { candidate, LoopEntryKind::presentationLatency,
             current ? LoopEntryFailure::none : LoopEntryFailure::observingCycle, current };
}
}
