#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace hypha::signal_product::isolated
{
// Observation seam only. None of these quantities is the configured I/O buffer,
// an endpoint registration, confirmation that output is quiet, or a start permit.
struct StoppedProcessing
{
    std::uint64_t process {}, route {}, pair {}, generation {}, prepare {};
    std::uint64_t ordinal {}, preTurn {}, ns {};
    std::int64_t render {}, stoppedProject {};
    std::uint32_t rate {}, frames {};
    std::uint8_t channels {}, precision {}, nativeClock {};
    bool realTime {}, knownStopped {}, audioNormal {};
};

struct MeasuredPairOffset
{
    std::uint64_t process {}, route {}, pair {}, generation {};
    std::uint64_t prePrepare {}, postPrepare {}, observedNs {};
    std::int64_t k {};
    bool independentMarker {};
};

struct ObservedStoppedShaping
{
    std::uint32_t processingFrames {};
    std::int64_t nextPreFrame {};
    explicit operator bool() const noexcept { return processingFrames != 0; }
};

class MeasuredStoppedProcessingWindow
{
    using Word = std::uint64_t;
    static constexpr Word maxGap = 100'000'000;
    static bool member(const StoppedProcessing& b) noexcept
    {
        return b.process && b.route && b.pair && b.generation && b.prepare
            && b.ordinal && b.preTurn && b.ns && b.render >= 0 && b.nativeClock > 0 && b.nativeClock <= 3
            && b.frames > 0 && b.frames <= 4096 && b.rate >= 8000 && b.rate <= 384000
            && (b.channels == 1 || b.channels == 2) && (b.precision == 32 || b.precision == 64)
            && b.render <= std::numeric_limits<std::int64_t>::max()-b.frames
            && b.realTime && b.knownStopped && b.audioNormal;
    }
    static bool linked(const StoppedProcessing& a,const StoppedProcessing& b) noexcept
    {
        return a.process == b.process && a.route == b.route && a.pair == b.pair
            && a.generation == b.generation && a.frames == b.frames && a.rate == b.rate
            && a.channels == b.channels && a.precision == b.precision && a.nativeClock == b.nativeClock
            && a.stoppedProject == b.stoppedProject;
    }
    static bool fresh(Word now,Word prev) noexcept { return prev && now >= prev && now-prev < maxGap; }
    static bool adjacent(const StoppedProcessing& a, const StoppedProcessing& b) noexcept
    {
        return linked(a,b) && a.prepare == b.prepare && b.ns > a.ns && fresh(b.ns,a.ns)
            && b.ordinal > a.ordinal && b.ordinal - a.ordinal == 1
            && b.preTurn > a.preTurn && b.preTurn-a.preTurn == 1
            && b.render == a.render+a.frames;
    }
public:
    // Called on a stable paired non-RT snapshot. Absolute native frame movement
    // is required even though the project cursor is stopped.
    bool push(const StoppedProcessing& pre,const StoppedProcessing& post,
              const MeasuredPairOffset& proof,Word now) noexcept
    {
        if (!member(pre) || !member(post) || !linked(pre,post) || pre.preTurn != post.preTurn
            || !fresh(post.ns,pre.ns) || post.ns == pre.ns || !fresh(now,post.ns)
            || !proof.independentMarker || proof.process != pre.process || proof.route != pre.route
            || proof.pair != pre.pair || proof.generation != pre.generation
            || proof.prePrepare != pre.prepare || proof.postPrepare != post.prepare
            || !fresh(now,proof.observedNs) || proof.observedNs > pre.ns
            || post.render-pre.render != proof.k)
        {
            count = 0;
            return false;
        }
        if (count && (!adjacent(last[0],pre) || !adjacent(last[1],post) || seenK != proof.k
                       || proof.observedNs < lastMarkerNs))
        {
            count = 0;
            return false;
        }
        last = {pre,post};
        seenK = proof.k;
        lastMarkerNs = proof.observedNs;
        if (count < 8) ++count;
        return true;
    }
    ObservedStoppedShaping exactForNextPair(Word now) const noexcept
    {
        return count == 8 && fresh(now,last[1].ns)
            ? ObservedStoppedShaping{last[0].frames,last[0].render+last[0].frames} : ObservedStoppedShaping{};
    }
    void invalidate() noexcept { count = 0; }
private:
    std::array<StoppedProcessing, 2> last {};
    std::int64_t seenK {};
    Word lastMarkerNs {};
    unsigned count {};
};
}
