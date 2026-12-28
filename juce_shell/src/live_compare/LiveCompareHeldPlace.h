#pragma once
#include "LiveCompareLoopEntry.h"
#include "LiveCompareRunOrigin.h"
#include <cmath>
#include <cstdint>

namespace hypha::live_compare
{
// How far the two places are from what `distance` says, to the sample. The two are on either side of a wrap for as
// long as the delay lasts: the difference is then about a lap, and nothing exact is said.
inline bool placeOffset (const BlockClock& pre, const BlockClock& post, std::int64_t distance, std::int64_t& off) noexcept
{
    std::int64_t preOrigin = 0, postOrigin = 0, now = 0;
    return checkedClockSubtract (pre.clock, pre.project, preOrigin)
        && checkedClockSubtract (post.clock, post.project, postOrigin)
        && checkedClockSubtract (postOrigin, preOrigin, now) && checkedClockSubtract (now, distance, off);
}

// PRE's place now, not where its anchor was taken: a run that began a sample before the range is inside it since.
inline bool insideRange (const LoopAnchor& anchor, const BlockClock& block, double rate) noexcept
{
    std::int64_t since = 0;
    return anchor.loopKnown && anchor.loop.usable (rate) && checkedClockSubtract (block.project, anchor.project, since)
        && anchor.loop.ppq + anchor.loop.beats (since, rate) >= anchor.loop.start - 0.5 * anchor.loop.beats (1, rate);
}

// A host may name the start of the range for as long as the delayed tail of the last lap still plays: POST's place
// then stands still where PRE's says it is before the start. That is a wait, not a delay that changed.
inline bool heldAtStart (const LoopAnchor& anchor, const BlockClock& post, std::int64_t off, double rate) noexcept
{
    if (off > -2 || ! LoopContext::identical (post.loop.ppq, post.loop.start) || ! anchor.loop.sameRange (post.loop)) return false;
    const auto start = static_cast<double> (anchor.project) - (anchor.loop.ppq - anchor.loop.start) * 60.0 * rate / anchor.loop.bpm;
    return std::abs (static_cast<double> (post.project) - start) <= 1.01;
}

// A proven distance is refuted: the places both sides name are not that far apart, to the sample. What a
// rounded lap allows for is never a reason to keep a distance that is one sample out. Content clocks prove their
// distance on the clock itself; a place before the range is a host's wrap shape. One sample counts at once where the
// host's own reports name both places, and past a wrap one of them has yet to report once both have and it is still there.
class PlaceCheck
{
public:
    bool refutes (LoopEntryKind kind, std::int64_t k, const LoopAnchor& anchor, const BlockClock& pre,
                  std::uint16_t reports, const BlockClock& post, double rate) noexcept
    {
        std::int64_t off = 0;
        if ((kind != LoopEntryKind::linear && kind != LoopEntryKind::boundedEngine
             && kind != LoopEntryKind::presentationLatency)
            || ! insideRange (anchor, pre, rate) || ! post.loop.usable (rate) || post.loop.ppq < post.loop.start
            || cubaseCycleClock (post) || logicRender (post) || reaperRuntimeAge (pre, post) > 0
            || ! placeOffset (pre, post, k, off) || heldAtStart (anchor, post, off, rate)) return false;
        const auto half = 0.5 * loopRangeSamples (anchor.loop, rate);
        // On either side of a wrap the two are a lap apart. With PRE past it, that is the lap PRE measured last,
        // however the laps differ. With POST past it, PRE has yet to measure that lap: it may be the first one of
        // the other length, so one sample says nothing until PRE's next report. No range is taken for a whole number
        // of samples: a host may round one either way, and a dropped distance is heard where one sample is not.
        const bool unmeasured = off > half;
        if (std::abs (static_cast<double> (off)) > half)
            off += off < 0 ? std::abs (anchor.loopSamples) : -std::abs (anchor.loopSamples);
        if (std::abs (static_cast<double> (off)) > half || (unmeasured && std::abs (off) == 1)) return false;
        // Studio Pro's AU rounds the last sample of a delayed tail up to the start itself: that one block says nothing.
        const bool atStart = LoopContext::identical (post.loop.ppq, post.loop.start);
        if (std::abs (off) == 1 && atStart && ! excused && off != doubt) { excused = true; return false; }
        if (! atStart) excused = false;
        if (std::abs (off) != 1 || (! pre.namedPastWrap && ! post.namedPastWrap)) { doubt = 0; return off != 0; }
        if (off != doubt) { doubt = off; report = reports; preAgain = postAgain = false; }
        preAgain = preAgain || reports != report; postAgain = postAgain || ! post.positionInterpolated;
        return preAgain && postAgain;
    }
    // A tail named before the range is a place past its start: the next start is met anew.
    void tail() noexcept { excused = false; }
private:
    std::int64_t doubt = 0;
    std::uint16_t report = 0;
    bool preAgain = false, postAgain = false, excused = false;
};

// One side's clock or place went missing while the cycle played: its run no longer has an origin, but the delay
// between the two has not changed. It is taken again only where PRE's place one delay ago is POST's now, to the
// sample. A delay that did change is measured again from the proven one, up to half a lap either way. Positions name a
// place in the range, not a lap: a delay that grew by a whole lap meanwhile gives the same place one lap apart.
enum class HeldPlace { unknown, split, same, moved, another };
inline HeldPlace heldPlace (const LoopAnchor& anchor, const BlockClock& pre, const BlockClock& post, double rate,
                            std::int64_t capacity, std::int64_t& distance) noexcept
{
    const auto lap = loopRangeSamples (anchor.loop, rate);
    if (! anchor.loopKnown || post.positionInterpolated || pre.positionInterpolated || ! runOriginPair (pre, post)
        || lap < runOriginMinimumSeconds * rate || presentationContradicts (pre, post, distance)) return HeldPlace::unknown;
    std::int64_t off = 0;
    if (! placeOffset (pre, post, distance, off)) return HeldPlace::unknown;
    if (std::abs (static_cast<double> (off)) > 0.5 * lap) return HeldPlace::split;
    if (off != 0 && (! checkedClockAdd (distance, off, distance)
                     || std::abs (static_cast<double> (distance)) > 0.5 * lap
                     || presentationContradicts (pre, post, distance))) return HeldPlace::another;
    return ! loopAddressIsCurrent (anchor, pre, post, distance, rate, capacity) ? HeldPlace::unknown
        : off == 0 ? HeldPlace::same : HeldPlace::moved;
}
}
