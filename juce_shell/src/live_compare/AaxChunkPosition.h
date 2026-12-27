#pragma once
#include "AaxAnalysisClock.h"
#include "LiveCompareLoopCycle.h"

#include <cmath>
#include <cstdint>

namespace hypha::live_compare
{
// With an I/O insert in the chain, Pro Tools runs the inserts after it at the hardware buffer but
// still names one transport position per engine chunk. At a 256-frame buffer and a 1024-frame
// chunk POST sees the same position for four callbacks and then a step of 1024, while the DAE clock
// advances by exactly 256 in every callback. Measured on Pro Tools 2026.4.1 at 48 kHz.
//
// Those repeats are not seeks, but nothing but the host's own numbers may say so. A chunk is
// accepted only when, while the position stood still, the DAE clock advanced by the same block
// length in every callback, and the next position steps by exactly the frames of those callbacks.
// Until one has closed that way this class changes no bit of any block: the repeats go on to the
// ordinary rules, which refuse them as they always did, and a loop as short as a callback, which
// repeats its position for good, stays what those rules say it is. After a proof, anything else
// (another step, a moved clock, another block length, a stop) ends it, and the host's own numbers
// go back to the ordinary rules. The proof belongs to one engine: a new rate, clock certificate or
// prepared format starts again from a closed chunk. A chunk's one report names one PPQ too: inside
// a proven chunk a repeated position whose PPQ moved or is missing ends the proof and refuses that
// block.
//
// Named positions fill the callbacks the host did not report. They are not observations, so they
// never count towards K's calibration on either side (positionInterpolated), and a loop's sample
// length is never derived from PPQ. The callbacks past a first wrap stay unnamed, the host's next
// report measures the cycle (chunkCycleSamples) and later wraps use that measurement. Only those
// callbacks wait: the measured cycle lets K be proven again at once, without another lap. The
// measurement belongs to one loop: leaving it, or a new range or tempo, discards it. A wrap keeps a
// proven chunk but never proves one, and only a reported PPQ that crossed the loop end is a wrap.
// A wrap seen before any proof is kept apart and counts only once a chunk of the same length closes.
//
// Certified Pro Tools AddClock only; every other clock, and every linear block, passes through
// unchanged. Audio Thread, one per side, fixed size. Nothing survives a break.
class AaxChunkPosition
{
public:
    void apply (BlockClock& block, double rate, bool compensationOff = false) noexcept
    {
        if (compensationOff) { reset(); return; }
        if (state != State::idle && (! sameClockProof (proof, block) || ! LoopContext::identical (rate, proofRate)))
            reset();
        if (! certifiedAaxClock (block) || block.transportRestart) { reset(); return; }
        const bool continuing = state != State::idle && block.clock == nextClock && block.frames == frames;
        const bool sameLoop = block.loop.active == proof.loop.active
            && (! block.loop.active || block.loop.sameRange (proof.loop));
        const bool repeats = continuing && sameLoop && block.project == head;
        const bool samePpq = ! proof.loop.active || ppqRepeats (block, rate);
        if (repeats && state == State::proven && ! samePpq) { refuse (block); return; }
        if (repeats && samePpq && (state != State::proven || elapsed < chunk))
        {
            if (state != State::proven) state = State::open;
            else if (! name (block, rate)) { refuse (block); return; }
            if (! checkedClockAdd (elapsed, frames, elapsed)) { refuse (block); return; }
        }
        else
        {
            const auto pendingCycle = earlyCycle;
            const auto pendingChunk = earlyChunk;
            earlyCycle = {}; earlyChunk = 0; // only the very next closed chunk can confirm the wrap
            const bool closed = continuing && closes (block, rate);
            if (closed && state != State::proven && block.loop.sameRange (proof.loop) && elapsed == pendingChunk)
                cycle = pendingCycle;
            if (closed) { chunk = elapsed; state = State::proven; }
            else state = State::anchored;
            if (! closed || ! block.loop.active || ! block.loop.sameRange (proof.loop)) cycle = {};
            head = block.project; proof = ChunkProof (block); proofRate = rate; frames = block.frames; elapsed = frames;
        }
        if (! checkedClockAdd (block.clock, block.frames, nextClock)) { refuse (block); return; }
        block.chunkCycleSamples = state == State::proven ? cycle.published() : 0;
    }

    void reset() noexcept { *this = {}; }
    bool proven() const noexcept { return state == State::proven; }

private:
    enum class State : std::uint8_t { idle, anchored, open, proven };

    // Only a proof may withhold a block. Without one the block passes as the host reported it.
    void refuse (BlockClock& block) noexcept
    {
        if (state == State::proven) block.projectValid = false;
        reset();
    }

    // The same report, within the one sample any host may round. A missing value compares false.
    bool ppqRepeats (const BlockClock& block, double rate) const noexcept
    { return std::abs (block.loop.ppq - proof.loop.ppq) <= proof.loop.beats (1, rate) + 1.0e-9; }

    // The report after a chunk. Only an exact step proves one. A proven chunk also survives the
    // host's own wrap, the one native measurement of the cycle: samples decide the length, and the
    // reported PPQ must have crossed the loop end. PPQ's rounding allowance never passes a step.
    bool closes (const BlockClock& block, double rate) noexcept
    {
        std::int64_t step = 0, measured = 0;
        if (state == State::anchored || (state == State::proven && elapsed != chunk)
            || ! checkedClockSubtract (block.project, head, step)
            || ! checkedClockSubtract (elapsed, step, measured)) return false;
        const bool looping = proof.loop.active && block.loop.active;
        if (looping && ! loopPositionMatches (proof.loop, head, elapsed, block.loop, block.project, rate)) return false;
        if (measured == 0) return true;
        const auto reached = proof.loop.advance (elapsed, rate);
        if (! looping || block.loop.ppq >= proof.loop.ppq
            || (reached >= proof.loop.ppq && reached < proof.loop.end - proof.loop.beats (1, rate) - 1.0e-9)) return false;
        if (state != State::proven) { earlyCycle = {}; if (measured > 0) earlyCycle.take (measured); earlyChunk = elapsed; return false; }
        if (! cycle.admits (measured)) return false;
        cycle.take (measured);
        return true;
    }

    // False only when the arithmetic ends the proof. Past an unmeasured wrap the block stays
    // unnamed and the proof waits for the host's next report.
    bool name (BlockClock& block, double rate) noexcept
    {
        std::int64_t position = 0;
        if (! checkedClockAdd (head, elapsed, position)) return false;
        auto ppq = block.loop.ppq;
        if (proof.loop.usable (rate))
        {
            ppq = proof.loop.advance (elapsed, rate);
            if (ppq < proof.loop.ppq) // this callback lies past the wrap
            {
                if (cycle.last <= chunk) { block.projectValid = false; return true; } // one wrap per chunk, measured
                if (! checkedClockSubtract (position, cycle.last, position)) return false;
                block.namedPastWrap = true;
            }
        }
        block.project = position;
        block.loop.ppq = ppq;
        block.positionInterpolated = true;
        return true;
    }

    State state = State::idle;
    std::int64_t head = 0, nextClock = 0, elapsed = 0, chunk = 0, earlyChunk = 0;
    MeasuredLaps cycle, earlyCycle;
    std::int32_t frames = 0;
    double proofRate = 0.0;
    // Keep exactly the fields used across callbacks. The REAPER measurement stamp
    // and other per-callback diagnostics are not part of the AAX clock certificate.
    struct ChunkProof
    {
        LoopContext loop;
        std::uint64_t runtimeChainA = 0, runtimeChainB = 0, runtimeRevision = 0;
        std::uint32_t maximumDelaySamples = 0, outputPresentationSamples = 0;
        std::uint8_t clockBasis = 0, clockAuthority = 0, presentationSource = 0;
        bool outputPresentationValid = false;

        ChunkProof() = default;
        explicit ChunkProof (const BlockClock& b) noexcept
            : loop (b.loop), runtimeChainA (b.runtimeChainA), runtimeChainB (b.runtimeChainB),
              runtimeRevision (b.runtimeRevision), maximumDelaySamples (b.maximumDelaySamples),
              outputPresentationSamples (b.outputPresentationSamples), clockBasis (b.clockBasis),
              clockAuthority (b.clockAuthority), presentationSource (b.presentationSource),
              outputPresentationValid (b.outputPresentationValid) {}
    };
    ChunkProof proof;
};
}
