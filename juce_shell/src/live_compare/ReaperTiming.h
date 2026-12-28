#pragma once
#include "LiveCompareBlockClock.h"
#include "LiveCompareLoopCycle.h"

namespace hypha::live_compare
{
// Supported *verified address* envelope, not a host-wide PDC guarantee. 65536 is the
// planned delay stress limit, 8192 the supported scheduling/block allowance. The
// measured 4096-delay maximum age (4608 at 96 kHz / 512) is not used as a bound.
// Relative PRE advance was one block with anticipative processing on and off. 8192 is
// the predeclared scheduling/block allowance, not a fit to that observed maximum, nor
// the host's playhead render-ahead setting. Initial loops require the separate chain API
// bound, complete native interval coverage and runtime age checks; D is never guessed
// from the newest PCM or ring capacity. Other schedules remain host acceptance cases.
struct ReaperTimingLimits
{
    static constexpr std::int64_t delay = 65536;
    static constexpr std::int64_t scheduling = 8192;
    static constexpr std::int64_t age = delay + scheduling;
};

inline bool reaperProcessing (const BlockClock& block) noexcept
{
    return block.clockBasis == static_cast<std::uint8_t> (ClockBasis::reaperProcessing)
        && block.clockAuthority == static_cast<std::uint8_t> (ClockAuthority::certifiedProject);
}

// The mailbox supplies no token until the timer has seen this run twice, or after a revocation.
// An absent token is not a changed one: once both sides have supplied one that block is
// unverified and sounds POST, but the proven K, the PRE generation and a Blind trial are not
// revoked. A different token still is a changed proof.
inline bool reaperTokenAbsent (const BlockClock& block) noexcept
{
    return reaperProcessing (block) && block.runtimeChainA == 0 && block.runtimeChainB == 0
        && block.runtimeRevision == 0;
}

// Carries the last supplied token across an absent block, so the next supplied token is
// compared with the proven one rather than with the gap.
inline void retainReaperToken (BlockClock& block, const BlockClock& previous) noexcept
{
    if (! reaperTokenAbsent (block)) return;
    block.runtimeChainA = previous.runtimeChainA;
    block.runtimeChainB = previous.runtimeChainB;
    block.runtimeRevision = previous.runtimeRevision;
    block.maximumDelaySamples = previous.maximumDelaySamples;
}

// The first token after a start names the chain those absent blocks ran on; nothing proven
// yet can disagree with it. Without this the whole pair would re-prove moments after starting.
inline void adoptFirstReaperToken (BlockClock& proven, const BlockClock& block) noexcept
{
    if (! reaperTokenAbsent (proven) || reaperTokenAbsent (block)) return;
    proven.runtimeChainA = block.runtimeChainA;
    proven.runtimeChainB = block.runtimeChainB;
    proven.runtimeRevision = block.runtimeRevision;
    proven.maximumDelaySamples = block.maximumDelaySamples;
}

// A burst pause is only a scheduling observation. Defer a raw wall gap to the pair
// check when this side's actual project movement and counter are continuous. A
// whole-lap pause cannot use repeated project positions as that witness.
class ReaperCallbackContinuity
{
public:
    bool breaks (const BlockClock& block, bool wallGap, double rate) noexcept
    {
        if (!reaperProcessing (block)) { havePrevious = false; cycles.reset(); return false; }
        const auto cycle = cycles.observe (block, rate);
        std::int64_t projectEnd = 0, clockEnd = 0;
        const bool linear = havePrevious && !previous.loop.active && !block.loop.active
            && checkedClockAdd (previous.project, previous.frames, projectEnd) && block.project == projectEnd;
        const bool wrap = havePrevious && cycle.known && !cycle.changed
            && loopPositionMatches (previous.loop, previous.project, previous.frames,
                                    block.loop, block.project, rate)
            && block.wallNanos >= previous.wallNanos
            && static_cast<double> (block.wallNanos - previous.wallNanos) * rate
                < static_cast<double> (cycle.samples) * 1.0e9;
        const bool continuous = havePrevious && previous.playing && block.playing
            && previous.clockValid && block.clockValid && previous.projectValid && block.projectValid
            && checkedClockAdd (previous.clock, previous.frames, clockEnd)
            && block.clock == clockEnd && (linear || wrap);
        previous = block; havePrevious = true;
        return wallGap && !continuous;
    }
private:
    BlockClock previous;
    LoopCycleMeter cycles;
    bool havePrevious = false;
};

// Snapshot is the existing coherent PRE timing publication. Sequence/generation,
// both counters and project movement all matter; merely raising a wall-gap timeout
// would admit a skipped side. No allocation, host API, wall-clock read or PCM scan.
class ReaperPairContinuity
{
public:
    template <typename Snapshot>
    TimelineBreak observe (const Snapshot& pre, const BlockClock& post) noexcept
    {
        if (!reaperProcessing (post)) { reset(); return TimelineBreak::none; }
        TimelineBreak loss = TimelineBreak::none;
        if (!pre.active || !reaperProcessing (pre.block)) loss = TimelineBreak::clockMissing;
        else if (havePrevious)
        {
            if (pre.ownerA != ownerA || pre.ownerB != ownerB) loss = TimelineBreak::sourceChanged;
            else if (pre.generation != generation) loss = pre.cause;
            else
            {
                std::int64_t delta = 0, projectDelta = 0, postEnd = 0;
                const bool validDelta = checkedClockSubtract (pre.block.clock, preClock, delta);
                const auto publications = pre.sequence >= sequence ? (pre.sequence - sequence) / 2 : 0;
                const bool same = validDelta && pre.sequence == sequence && delta == 0;
                // Compare the minimum publication count without overflowing count * scheduling.
                const bool advanced = validDelta && delta > 0 && publications > 0
                    && publications <= static_cast<std::uint64_t> (delta)
                    && static_cast<std::uint64_t> ((delta - 1) / ReaperTimingLimits::scheduling) < publications;
                if (!same && !advanced) loss = TimelineBreak::callbackGap;
                if (loss == TimelineBreak::none && (post.wallGap || pre.block.wallGap)
                    && (!advanced || !checkedClockAdd (postClock, postFrames, postEnd) || post.clock != postEnd))
                    loss = TimelineBreak::callbackGap;
                if (loss == TimelineBreak::none && !post.loop.active && !pre.anchor.loopKnown
                    && (!checkedClockSubtract (pre.block.project, preProject, projectDelta) || projectDelta != delta))
                    loss = TimelineBreak::projectMoved;
            }
        }
        ownerA = pre.ownerA; ownerB = pre.ownerB; generation = pre.generation; sequence = pre.sequence;
        preClock = pre.block.clock; preProject = pre.block.project;
        postClock = post.clock; postFrames = post.frames;
        havePrevious = pre.active && post.playing;
        return loss;
    }
    void reset() noexcept { *this = {}; }
private:
    bool havePrevious = false;
    std::uint64_t ownerA = 0, ownerB = 0, generation = 0, sequence = 0;
    std::int64_t preClock = 0, preProject = 0, postClock = 0;
    std::int32_t postFrames = 0;
};
}
