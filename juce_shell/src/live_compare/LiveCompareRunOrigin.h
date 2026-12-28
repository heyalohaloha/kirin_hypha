#pragma once
#include "LiveCompareBlockClock.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hypha::live_compare
{
// The cycle range in samples; 0 when the block reports no usable range.
inline double loopRangeSamples (const LoopContext& loop, double rate) noexcept
{ return loop.usable (rate) ? (loop.end - loop.start) * (60.0 * rate / loop.bpm) : 0.0; }

// One side's clock-minus-project for the run it is playing, taken before that run first wraps.
//
// Inside a cycle a position names its lap only until the range repeats. Before that the project is
// as linear as with Cycle off, so the origins of PRE and POST for the SAME transport start give
// their distance by themselves, whatever the host reports about latency. An origin first taken in a
// later lap could be a whole lap out: none is made there. A distance already proven, on a line or in a
// cycle, stays the pair's while both clock proofs last, and is taken again only where the places agree
// (TimingObserver).
class RunOrigin
{
public:
    void observe (const BlockClock& block, double rate) noexcept
    {
        // The delayed POST may report the loop start until its own lap begins: that wait is not a new run.
        const auto step = timeline.observe (block, rate, static_cast<std::int64_t> (rate / 2.0));
        const bool running = block.playing && block.clockValid && block.projectValid && block.frames > 0;
        if (! running)
        {
            if (! block.playing)
            {
                stopped = true;
                stopEndKnown = block.clockValid && block.projectValid
                    && checkedClockAdd (block.clock, block.frames, stopEnd);
                stopProject = block.project;
            }
            // Playback whose first blocks give no clock or position: the start is no longer seen.
            else if (block.frames > 0)
                stopped = false;
            started = seen = closed = false;
            return;
        }
        const bool edited = started && block.loop.active && previous.loop.active
            && ! previous.loop.sameRange (block.loop);
        if (! started || step.broken || edited || ! sameProof (block))
        {
            // Hosts settle their first reports within a few callbacks of the same start.
            std::int64_t elapsed = 0;
            const bool settling = started && witnessed && ! closed && ! block.afterGap
                && step.cause != TimelineBreak::clockMoved && ! wrapShaped (block, rate)
                && checkedClockSubtract (block.clock, start, elapsed) && elapsed >= 0
                && static_cast<double> (elapsed) < 0.1 * rate;
            if (! settling)
            {
                witnessed = (stopped && ! staleStop (block, rate)) || block.transportRestart;
                start = block.clock;
            }
            stopped = seen = closed = false;
            started = true;
        }
        else if (! closed)
        {
            std::int64_t moved = 0;
            if (checkedClockSubtract (block.project, previous.project, moved) && moved == previous.frames)
                seen = checkedClockSubtract (block.clock, block.project, value);
            else closed = true; // the first wrap: the origin stays the first lap's
        }
        previous = block;
    }
    bool known() const noexcept { return started && seen; }
    bool sawStart() const noexcept { return started && witnessed; }
    std::int64_t origin() const noexcept { return value; }
    std::int64_t startClock() const noexcept { return start; }

private:
    bool sameProof (const BlockClock& block) const noexcept { return ! started || sameClockProof (previous, block); }
    // A stop that nothing observed for a whole lap, followed by playback away from the stopped
    // position, is not this run's start. A host that merely rests its plug-ins while stopped resumes
    // where it stood (a delayed POST at most half a second before), and keeps the start.
    bool staleStop (const BlockClock& block, double rate) const noexcept
    {
        const auto length = loopRangeSamples (block.loop, rate);
        std::int64_t unseen = 0, moved = 0;
        return stopEndKnown && length > 0.0 && checkedClockSubtract (block.clock, stopEnd, unseen)
            && static_cast<double> (unseen) >= length
            && (! checkedClockSubtract (block.project, stopProject, moved)
                || std::abs (static_cast<double> (moved)) > 0.5 * rate);
    }
    // A jump back by a lap (or by 0.1 s) is a wrap this timeline could not name, never a host settling.
    bool wrapShaped (const BlockClock& block, double rate) const noexcept
    {
        const auto length = loopRangeSamples (block.loop, rate);
        std::int64_t next = 0, back = 0;
        return length > 0.0 && checkedClockAdd (previous.project, previous.frames, next)
            && checkedClockSubtract (next, block.project, back) && back > 0
            && static_cast<double> (back) >= std::min (0.1 * rate, 0.5 * length);
    }
    LoopTimeline timeline;
    BlockClock previous;
    std::int64_t value = 0, start = 0, stopEnd = 0, stopProject = 0;
    bool stopEndKnown = false, stopped = false, started = false, witnessed = false, seen = false, closed = false;
};

// Hosts whose cycle has its own rule keep it: Logic, Cubase on macOS, REAPER VST3 and Pro Tools.
inline bool runOriginClock (const BlockClock& block) noexcept
{
    return block.clockBasis != static_cast<std::uint8_t> (ClockBasis::aaxEngine)
        && block.clockBasis != static_cast<std::uint8_t> (ClockBasis::reaperProcessing)
        && ! logicRender (block) && ! cubaseCycleClock (block);
}
inline bool runOriginPair (const BlockClock& pre, const BlockClock& post) noexcept
{
    constexpr auto content = static_cast<std::uint8_t> (ClockAuthority::certifiedContent);
    return runOriginClock (pre) && runOriginClock (post)
        && ! (pre.clockAuthority == content && post.clockAuthority == content);
}

// Positions name the lap only while the delay is shorter than the range: some hosts name a delayed
// POST a lap early, and a short range then turns the real delay into its remainder. No bound on the
// delay is reported, so ranges under a quarter second keep their other proofs only.
// What stays open above that is a delay of whole laps: PRE then sounds the same place of the range as POST, one
// pass of the loop away, and the first playback outside the range measures the delay again.
constexpr double runOriginMinimumSeconds = 0.25;

// A host that reports presentation latency must not contradict the positions; that proof keeps its rule.
inline bool presentationContradicts (const BlockClock& pre, const BlockClock& post, std::int64_t distance) noexcept
{
    if (pre.presentationSource == 0 || pre.presentationSource != post.presentationSource
        || ! pre.outputPresentationValid || ! post.outputPresentationValid
        || pre.outputPresentationSamples <= post.outputPresentationSamples) return false;
    const auto delay = static_cast<std::int64_t> (pre.outputPresentationSamples - post.outputPresentationSamples);
    std::int64_t difference = 0;
    return ! checkedClockSubtract (distance, delay, difference)
        || std::abs (static_cast<double> (difference)) > static_cast<double> (pre.frames) + post.frames;
}

// Both sides are playing the same transport start: they have run equally long. A quarter of a lap at most, and
// a quarter for the places below: two starts one lap from each other would need half a lap of late PRE reports.
inline bool sameRun (std::int64_t preClock, std::int64_t preStart, std::int64_t postClock,
                     std::int64_t postStart, double rate, double length) noexcept
{
    std::int64_t pre = 0, post = 0, difference = 0;
    return checkedClockSubtract (preClock, preStart, pre) && checkedClockSubtract (postClock, postStart, post)
        && checkedClockSubtract (pre, post, difference)
        && std::abs (static_cast<double> (difference)) <= 0.25 * std::min (rate, length);
}
// And from the same place. A side whose first callbacks went missing across the end of the range takes its
// first position a lap away from the other's; a delay named in the positions stays under a quarter of it.
inline bool sameLap (std::int64_t preStart, std::int64_t preOrigin, std::int64_t postStart,
                     std::int64_t postOrigin, double length) noexcept
{
    std::int64_t pre = 0, post = 0, difference = 0;
    return checkedClockSubtract (preStart, preOrigin, pre) && checkedClockSubtract (postStart, postOrigin, post)
        && checkedClockSubtract (pre, post, difference)
        && std::abs (static_cast<double> (difference)) <= 0.25 * length;
}
}
