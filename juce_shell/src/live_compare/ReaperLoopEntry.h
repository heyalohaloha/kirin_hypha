#pragma once
#include "ReaperTiming.h"
#include <algorithm>
#include <cstdlib>

namespace hypha::live_compare
{
inline void observeReaperIntervals (LinearIntervals& w, const BlockClock& previous,
                                    const BlockClock& block, double rate, bool restart) noexcept
{
    if (!reaperProcessing (block)) { w = {}; return; }
    std::int64_t end = 0, previousEnd = 0;
    if (!checkedClockAdd (block.clock, block.frames, end)) { w = {}; return; }
    const bool linear = !restart && w.end == block.clock
        && checkedClockAdd (previous.project, previous.frames, previousEnd) && block.project == previousEnd;
    if (!linear)
    {
        // A crossing callback is admitted by the current block proof. A later native
        // reading separately proves inheritance: the map splits at the next callback
        // start, not at the actual loop boundary inside the preceding callback.
        const bool split = !restart && w.end == block.clock && block.project < previous.project
            && previous.loop.usable (rate) && block.loop.usable (rate)
            && previous.loop.sameRange (block.loop)
            && loopPositionMatches (previous.loop, previous.project, previous.frames,
                                    block.loop, block.project, rate);
        if (split)
        {
            w.start = w.split; w.project = w.splitProject;
            w.split = block.clock; w.splitProject = block.project;
        }
        else w = { block.clock, block.project, block.clock, block.project, end };
    }
    w.end = end;
}

inline std::int64_t reaperRuntimeAge (const BlockClock& pre, const BlockClock& post) noexcept
{
    if (!reaperProcessing (pre) || !reaperProcessing (post)
        || pre.runtimeChainA == 0 || pre.runtimeChainB == 0 || post.runtimeRevision == 0
        || pre.runtimeRevision == 0 || pre.runtimeChainA != post.runtimeChainA
        || pre.runtimeChainB != post.runtimeChainB || pre.maximumDelaySamples != post.maximumDelaySamples
        || post.maximumDelaySamples > ReaperTimingLimits::delay)
        return 0;
    return static_cast<std::int64_t> (post.maximumDelaySamples) + ReaperTimingLimits::scheduling;
}

struct ReaperCandidateAddresses
{
    std::int64_t address = 0;
    unsigned count = 0;
    void inspect (std::int64_t lowest, std::int64_t a, std::int64_t p, std::int64_t b,
                  std::int64_t limit, std::int64_t oldest, const BlockClock& post) noexcept
    {
        std::int64_t offset = 0, candidate = 0, finish = 0;
        if (lowest >= b || !checkedClockSubtract (post.project, p, offset)
            || !checkedClockAdd (a, offset, candidate) || !checkedClockAdd (candidate, post.frames, finish)
            || candidate < lowest || candidate >= b || candidate < oldest || finish > limit) return;
        address = candidate; ++count;
    }
};

// Non-LOOP only. Establish the complete bounded search region before counting candidates.
// Do not use K to select one of two addresses, or treat a delay bound as a sample offset.
inline bool reaperLinearUniqueAddress (const LoopAnchor& anchor, const BlockClock& pre,
                                      const BlockClock& post, std::int64_t capacity,
                                      std::int64_t& address) noexcept
{
    const auto upper = static_cast<std::int64_t> (pre.w5Pdc.delay) + ReaperTimingLimits::scheduling;
    if (!reaperProcessing (pre) || !reaperProcessing (post) || !reaperRuntimeAge (pre, post)
        || ! (W5PdcPair { pre.w5Pdc, post.w5Pdc }).valid() || pre.w5Pdc.delay != pre.maximumDelaySamples
        || post.w5Pdc.delay != post.maximumDelaySamples || pre.runtimeExpired || post.runtimeExpired
        || pre.loop.active || post.loop.active || !anchor.linearKnown || anchor.loopKnown
        || !pre.playing || !post.playing || !pre.projectValid || !post.projectValid || !pre.clockValid || !post.clockValid
        || pre.positionInterpolated || post.positionInterpolated || pre.afterGap || post.afterGap
        || pre.wallGap || post.wallGap || pre.transportRestart || post.transportRestart
        || pre.frames <= 0 || post.frames <= 0 || pre.frames > ReaperTimingLimits::scheduling
        || post.frames > ReaperTimingLimits::scheduling || upper <= 0 || upper >= capacity) return false;
    const auto& w = anchor.intervals;
    std::int64_t end = 0, oldest = 0, splitOffset = 0, continued = 0;
    if (!checkedClockAdd (pre.clock, pre.frames, end) || w.end != end
        || !checkedClockSubtract (end, upper, oldest) || w.start > w.split || w.split > w.end
        || oldest < w.start || oldest < anchor.runStart || w.start > pre.clock) return false;
    ReaperCandidateAddresses possible;
    // A grid split with the exact same linear map can be one continuous range. A second
    // origin is counted independently, never merged with or preferred over another.
    const bool sameMap = checkedClockSubtract (w.split, w.start, splitOffset)
        && checkedClockAdd (w.project, splitOffset, continued) && continued == w.splitProject;
    if (sameMap) possible.inspect (w.start, w.start, w.project, w.end, w.end, oldest, post);
    else
    {
        possible.inspect (w.start, w.start, w.project, w.split, w.split, oldest, post);
        possible.inspect (w.split, w.split, w.splitProject, w.end, w.end, oldest, post);
    }
    if (possible.count != 1) return false;
    address = possible.address;
    return true;
}

// Every possible address in [E-U,E) must be covered. Count mappings, not correlations or
// the newest arrival. Across the first PRE wrap the previous map remains until it ages out;
// POST can therefore still address its delayed tail before POST has observed any wrap.
// A POST callback need not share PRE's grid. With acrossWrap, a verified wrap joins the maps:
// a block may run from map one into map two, or start in the wrap's remainder, which is map two
// before its split. Project still names exactly one address, and the caller still needs K's.
// wholeAge asks for that coverage. Only a new K needs it, to exclude an older occurrence of the
// same position. A K proven on this chain is the delay itself: a restart cannot change it, so
// it returns on the first callback the new map names at its address.
inline bool reaperMappedAddress (const LoopAnchor& anchor, const BlockClock& pre,
                                 const BlockClock& post, double rate, std::int64_t capacity,
                                 bool acrossWrap, bool wholeAge, std::int64_t& start) noexcept
{
    const auto upper = reaperRuntimeAge (pre, post);
    if (pre.runtimeExpired || post.runtimeExpired || upper <= 0 || upper >= capacity || pre.frames <= 0 || post.frames <= 0
        || pre.frames > ReaperTimingLimits::scheduling || post.frames > ReaperTimingLimits::scheduling
        || !pre.playing || !post.playing || !pre.clockValid || !post.clockValid
        || !pre.projectValid || !post.projectValid || pre.afterGap || post.afterGap
        || !pre.loop.usable (rate) || !post.loop.usable (rate) || !pre.loop.sameRange (post.loop)
        || (anchor.loopSamples != 0 && std::abs (anchor.loopSamples) <= upper)) return false;
    const auto& w = anchor.intervals;
    std::int64_t end = 0, oldest = 0;
    if (!checkedClockAdd (pre.clock, pre.frames, end) || w.end != end
        || !checkedClockSubtract (end, upper, oldest) || (wholeAge && oldest < w.start)
        || w.start > w.split || w.split > w.end) return false;
    const bool joined = acrossWrap && w.start < w.split; // only a verified wrap leaves two maps
    ReaperCandidateAddresses possible;
    possible.inspect (w.start, w.start, w.project, w.split, joined ? w.end : w.split, oldest, post);
    possible.inspect (joined ? std::max (oldest, w.start) : w.split, w.split, w.splitProject,
                      w.end, w.end, oldest, post);
    if (possible.count == 1) start = possible.address;
    return possible.count == 1;
}

// One whole callback inside one map: the only address that can bind a new K.
inline bool reaperWindowAddress (const LoopAnchor& anchor, const BlockClock& pre,
                                 const BlockClock& post, double rate, std::int64_t capacity,
                                 std::int64_t& start) noexcept
{ return reaperMappedAddress (anchor, pre, post, rate, capacity, false, true, start); }

// A proven K keeps sounding through the wrap on any callback grid.
inline bool reaperProvenAddress (const LoopAnchor& anchor, const BlockClock& pre,
                                 const BlockClock& post, double rate, std::int64_t capacity,
                                 std::int64_t& start) noexcept
{ return reaperMappedAddress (anchor, pre, post, rate, capacity, true, false, start); }

// The same K, returning after a restart of this chain: whole callback inside one map, at K's address.
inline bool reaperHeldAddress (const LoopAnchor& anchor, const BlockClock& pre,
                               const BlockClock& post, double rate, std::int64_t capacity,
                               std::int64_t k) noexcept
{
    std::int64_t address = 0, expected = 0;
    return reaperMappedAddress (anchor, pre, post, rate, capacity, false, false, address)
        && checkedClockSubtract (post.clock, k, expected) && address == expected;
}
}
