#pragma once
#include "LiveCompareClock.h"
#include "LiveCompareLoop.h"
#include "LiveCompareIntervals.h"
#include "W5PdcStamp.h"
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace hypha::live_compare
{
// One host callback. Project/musical coordinates corroborate a continuous-clock address;
// neither a repeated position nor callback arrival order identifies its occurrence.
struct BlockClock
{
    std::int64_t clock = 0, project = 0;
    std::int32_t frames = 0;
    bool clockValid = false, projectValid = false, playing = false, afterGap = false;
    std::uint8_t clockBasis = 0, clockAuthority = 0, presentationSource = 0;
    bool outputPresentationValid = false;
    std::uint32_t outputPresentationSamples = 0, maximumDelaySamples = 0;
    LoopContext loop;
    // One wall reading for gap/expiry rejection and the chain display, never a PCM coordinate
    // or an independent alignment proof. Thread identity is diagnostic only.
    std::uint64_t wallNanos = 0, thread = 0;
    bool transportRestart = false; // explicit stopped host notification since the previous render
    bool positionInterpolated = false; // a proven AAX chunk names this block; the host reported no position for it
    bool namedPastWrap = false; // so named past a wrap, by the length of the lap before: until the next report one sample may be out
    std::int64_t chunkCycleSamples = 0; // the loop length two host reports of a proven chunk measured; 0 unknown, negative: laps of two lengths
    bool wallGap = false; // raw scheduling observation; REAPER additionally requires paired continuity
    // Opaque non-RT chain/configuration fingerprints; no host pointer crosses into the ring.
    std::uint64_t runtimeChainA = 0, runtimeChainB = 0, runtimeRevision = 0;
    std::uint64_t compensationProof = 0; // POST host compensation snapshot for this callback only
    bool runtimeExpired = false; // freshness withholds this block; identity still fences changes
    W5PdcStamp w5Pdc; // independent stricter same-callback measurement evidence, not LISTEN authority
};

struct LoopAnchor
{
    bool linearKnown = false, loopKnown = false;
    std::int64_t runStart = 0, runProject = 0, clock = 0, project = 0, loopSamples = 0;
    LoopContext loop;
    LinearIntervals intervals;
};

template <typename PreviousClock>
inline bool sameClockProof (const PreviousClock& a, const BlockClock& b) noexcept
{
    return a.clockBasis == b.clockBasis && a.clockAuthority == b.clockAuthority
        && a.runtimeChainA == b.runtimeChainA && a.runtimeChainB == b.runtimeChainB
        && a.runtimeRevision == b.runtimeRevision
        && a.maximumDelaySamples == b.maximumDelaySamples
        && a.presentationSource == b.presentationSource
        && a.outputPresentationValid == b.outputPresentationValid
        && (! a.outputPresentationValid
            || a.outputPresentationSamples == b.outputPresentationSamples);
}

inline bool logicRender (const BlockClock& b) noexcept
{
    return b.clockBasis == static_cast<std::uint8_t> (ClockBasis::audioUnitRender)
        && b.clockAuthority == static_cast<std::uint8_t> (ClockAuthority::logicRender);
}

// Logic's render stamps name the compensated content sample, including cycle occurrences.
// The simultaneously observed PRE/POST distance must independently equal the host's output
// presentation difference. Missing, reverse or contradictory reports grant no permission.
// Logic reports its cycle range even with Cycle off, while PRE publishes a range only for an
// active cycle; with Cycle off on both sides the range is not part of the pair.
inline bool logicRenderPair (const BlockClock& pre, const BlockClock& post) noexcept
{
    std::int64_t distance = 0;
    return logicRender (pre) && logicRender (post) && pre.clockValid && post.clockValid
        && pre.projectValid && post.projectValid && pre.playing && post.playing
        && !pre.afterGap && !post.afterGap && pre.frames > 0 && pre.frames == post.frames
        && pre.presentationSource == 2 && post.presentationSource == 2
        && pre.outputPresentationValid && post.outputPresentationValid
        && pre.outputPresentationSamples >= post.outputPresentationSamples
        && checkedClockSubtract (pre.clock, post.clock, distance)
        && distance == static_cast<std::int64_t> (pre.outputPresentationSamples - post.outputPresentationSamples)
        && ((! pre.loop.active && ! post.loop.active) || pre.loop.sameRange (post.loop));
}

inline bool cubaseCycleClock (const BlockClock& block) noexcept
{ return block.clockAuthority == static_cast<std::uint8_t> (ClockAuthority::cubaseCycleContent); }

// The observed Cubase serial callback pair carries the same compensated content origin.
// Presentation independently fences its PDC distance, including zero and whole-loop delays.
// Repeated PPQ/sample positions cannot excuse another occurrence of either continuous clock.
inline bool cubaseCyclePair (const BlockClock& pre, const BlockClock& post) noexcept
{
    std::int64_t distance = 0;
    const auto basis = static_cast<std::uint8_t> (ClockBasis::vst3Continuous);
    return cubaseCycleClock (pre) && cubaseCycleClock (post)
        && pre.clockBasis == basis && post.clockBasis == basis
        && pre.clockValid && post.clockValid && pre.projectValid && post.projectValid
        && pre.playing && post.playing && !pre.afterGap && !post.afterGap
        && pre.frames > 0 && pre.frames == post.frames
        && pre.presentationSource == 1 && post.presentationSource == 1
        && pre.outputPresentationValid && post.outputPresentationValid
        && pre.outputPresentationSamples >= post.outputPresentationSamples
        && checkedClockSubtract (pre.clock, post.clock, distance)
        && distance == static_cast<std::int64_t> (pre.outputPresentationSamples - post.outputPresentationSamples)
        && pre.loop.sameRange (post.loop);
}

// Where a host that takes the delay off PRE's place names POST: PRE's own report, moved back to `start`.
inline bool placeBehind (const BlockClock* pre, std::int64_t start, std::int64_t& place) noexcept
{
    std::int64_t since = 0;
    return pre != nullptr && pre->playing && pre->clockValid && pre->projectValid && ! pre->afterGap
        && ! pre->positionInterpolated && checkedClockSubtract (start, pre->clock, since)
        && checkedClockAdd (pre->project, since, place);
}

// Measured Studio Pro AU boundary: PPQ clamps, native samples remain one lap before start: the host takes the
// delay off the place PRE has now. PRE's own report names that place (`native`) to the sample, however long this
// lap was; the musical length of a lap is a fraction of a sample away from it. Below zero the host names the tail
// up to one sample late, never early. A clamped native sample or an extra lap is not this observation.
inline bool tailBehind (const LoopAnchor& anchor, const BlockClock& block, std::int64_t native, double expected,
                        double rate) noexcept
{
    const auto samplesPerBeat = 60.0 * rate / anchor.loop.bpm;
    const auto loopStart = static_cast<double> (anchor.project) + (anchor.loop.start - anchor.loop.ppq) * samplesPerBeat;
    const auto length = (anchor.loop.end - anchor.loop.start) * samplesPerBeat;
    return ! block.positionInterpolated && LoopContext::identical (block.loop.ppq, block.loop.start)
        && static_cast<double> (native) < loopStart
        // Up to a sample for this lap, one for the lap before it, and the one named late: the lap, not the distance.
        && std::abs (static_cast<double> (block.project) - (expected - length)) <= 3.01
        && block.project >= native && block.project <= native + (native < 0 ? 1 : 0);
}

// One shared rule for a previously proven K, whether observed before or during an audition.
// This NEVER derives K, a PCM index, or a new lap from musical coordinates.
inline bool corroborateLoop (const LoopAnchor& anchor, const BlockClock& block,
                            std::int64_t start, double rate, BlockClock& verified,
                            const BlockClock* preProof = nullptr) noexcept
{
    if (cubaseCycleClock (block) || (preProof != nullptr && cubaseCycleClock (*preProof)))
        if (preProof == nullptr || start != block.clock || !cubaseCyclePair (*preProof, block)) return false;
    if (! block.loop.usable (rate) || ! anchor.loopKnown || ! anchor.loop.sameRange (block.loop)) return false;
    std::int64_t native = 0;
    const bool behind = placeBehind (preProof, start, native);
    if (start < anchor.clock)
    {
        std::int64_t offset = 0, expected = 0;
        if (! anchor.linearKnown || start < anchor.runStart
            || ! checkedClockSubtract (start, anchor.runStart, offset)
            || ! checkedClockAdd (anchor.runProject, offset, expected)) return false;
        if (block.project == expected) return true;
        // The cycle came on less than the delay before its end: PRE is past the wrap, POST not yet at the anchor.
        const auto within = anchor.loop.ppq + static_cast<double> (expected - anchor.project) * anchor.loop.bpm / (60.0 * rate);
        if (! behind || within < anchor.loop.start || within >= anchor.loop.end
            || ! tailBehind (anchor, block, native, static_cast<double> (expected), rate)) return false;
        verified.project = expected;
        verified.loop.ppq = within;
        return true;
    }
    std::int64_t offset = 0;
    if (! checkedClockSubtract (start, anchor.clock, offset)) return false;
    // A host that goes back by one whole number of samples leaves the musical length of the range by a fraction of
    // a sample each lap. The measured laps are taken out as they were played, so that fraction never adds up.
    const auto played = offset;
    if (anchor.loopSamples > 0) offset %= anchor.loopSamples;
    // Studio Pro's AU (below) names the last sample of a tail one late, as the start itself: still the lap before.
    const bool lastOfTail = behind && native == -1 && block.project == 0 && ! block.positionInterpolated
        && LoopContext::identical (block.loop.ppq, block.loop.start);
    if (! lastOfTail && loopPositionMatches (anchor.loop, anchor.project, offset,
                                            block.loop, block.project, rate)) return true;
    // A host that keeps the exact musical place plays some laps alike before the first one of the other length: as
    // many as leave less than a sample between the two. POST may reach that one before PRE has measured it: the place
    // is then the musical one, a sample from the counted one, until PRE's next report.
    const bool firstOther = anchor.loopSamples > 0 && played != offset
        && static_cast<double> (played / anchor.loopSamples - 1)
               * std::abs (static_cast<double> (anchor.loopSamples)
                           - (anchor.loop.end - anchor.loop.start) * 60.0 * rate / anchor.loop.bpm) <= 1.0;
    if (firstOther && ! lastOfTail
        && loopPositionMatches (anchor.loop, anchor.project, played, block.loop, block.project, rate)) return true;
    // Named past a wrap whose laps differ, a position may be one more sample from what the host would have said. It is
    // no evidence for or against a distance: the host's next report is.
    if (block.positionInterpolated && (anchor.loopSamples < 0 || firstOther))
        for (const std::int64_t by : { -1, 1 })
        {
            std::int64_t beside = 0;
            if (checkedClockAdd (block.project, by, beside)
                && loopPositionMatches (anchor.loop, anchor.project, offset, block.loop, beside, rate)) return true;
        }
    const auto ppq = anchor.loop.advance (offset, rate);
    const auto samplesPerBeat = 60.0 * rate / anchor.loop.bpm;
    const auto loopStart = static_cast<double> (anchor.project)
        + (anchor.loop.start - anchor.loop.ppq) * samplesPerBeat;
    const auto expected = static_cast<double> (anchor.project) + (ppq - anchor.loop.ppq) * samplesPerBeat;
    const auto length = (anchor.loop.end - anchor.loop.start) * samplesPerBeat;
    if (! std::isfinite (expected) || ! std::isfinite (length) || ppq < anchor.loop.start || ppq >= anchor.loop.end
        || std::abs (expected) >= 9007199254740992.0) return false;
    // Measured Studio Pro VST3 boundary: PPQ reports the delayed tail BEFORE the start, and
    // native samples either clamp to the loop start (Windows) or name that same tail (macOS:
    // the host wraps POST's position the reported delay early). Only an already certified
    // content-clock address, a native-measured cycle and the reported positive PDC span can
    // corroborate it. PPQ never chooses start/K/PCM, and arbitrary positions or another lap
    // cannot pass this rule.
    if (preProof != nullptr && block.loop.ppq < block.loop.start)
    {
        const auto content = static_cast<std::uint8_t> (ClockBasis::vst3Continuous);
        const auto certified = static_cast<std::uint8_t> (ClockAuthority::certifiedContent);
        if (! block.playing || ! block.clockValid || ! block.projectValid || block.afterGap
            || block.frames <= 0 || preProof->afterGap || preProof->frames <= 0
            || start != block.clock || preProof->clockBasis != content || block.clockBasis != content
            || preProof->clockAuthority != certified || block.clockAuthority != certified
            || ! preProof->playing || ! preProof->clockValid || ! preProof->projectValid
            || ! preProof->outputPresentationValid || ! block.outputPresentationValid
            || preProof->presentationSource != 1 || block.presentationSource != 1
            || preProof->outputPresentationSamples <= block.outputPresentationSamples
            || anchor.loopSamples == 0
            || std::abs (length - std::abs (static_cast<double> (anchor.loopSamples))) > 1.01) return false;
        const auto delay = preProof->outputPresentationSamples - block.outputPresentationSamples;
        const auto tail = (block.loop.start - block.loop.ppq) * samplesPerBeat;
        const auto tolerance = block.loop.beats (1, rate) + 1.0e-9;
        if (! std::isfinite (tail) || tail > static_cast<double> (delay) + 1.01
            || (std::abs (static_cast<double> (block.project) - loopStart) > 1.01
                && std::abs (static_cast<double> (block.project) - (loopStart - tail)) > 1.01)
            || std::abs (static_cast<double> (anchor.loopSamples)) <= static_cast<double> (delay)
            || std::abs (block.loop.ppq + block.loop.end - block.loop.start - ppq) > tolerance)
            return false;
        verified.project = static_cast<std::int64_t> (std::llround (expected));
        verified.loop.ppq = ppq;
        return true;
    }
    if (! behind || ! tailBehind (anchor, block, native, expected, rate)) return false;
    verified.project = static_cast<std::int64_t> (std::llround (expected));
    verified.loop.ppq = ppq;
    return true;
}
}
