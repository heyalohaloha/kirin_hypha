#pragma once
#include "LiveCompareBlockClock.h"
#include "LiveCompareCalibration.h"
#include "LiveCompareLoopCycle.h"
#include "LiveCompareLoopEntry.h"
#include "LiveCompareHeldPlace.h"
#include "LiveCompareRunOrigin.h"
#include <atomic>
#include <cstdint>

namespace hypha::live_compare
{
// Fixed-size metadata, not a PCM history. Its generation spans only one verified PRE timeline.
// The sequence covers EVERY field; no reader combines a new clock with an old origin/anchor.
struct TimingHeader
{
    std::atomic<std::uint64_t> sequence { 0 }, generation { 0 };
    std::atomic<std::uint64_t> ownerA { 0 }, ownerB { 0 }; // immutable, one PRE mapping lifetime
    // bits0..2: active/linear/loop; bit3: wall gap; bit4: this callback's position was named;
    // bit5: `origin` is this run's before its first wrap; bit6: PRE saw the transport start;
    // bits8..15: generation cause; bits16..31: PRE's host reports so far (wraps).
    std::atomic<std::uint32_t> flags { 0 };
    std::atomic<std::uint32_t> proof { 0 }, outputPresentation { 0 }, maximumDelay { 0 };
    std::atomic<std::int64_t> clock { 0 }, project { 0 }, origin { 0 }, start { 0 };
    std::atomic<std::int32_t> frames { 0 };
    std::atomic<std::int64_t> loopClock { 0 }, loopProject { 0 }, loopSamples { 0 };
    std::atomic<double> ppq { 0 }, loopStart { 0 }, loopEnd { 0 }, bpm { 0 };
    // PRE's wall-clock reading and thread for this callback (LiveCompareChainTiming.h).
    std::atomic<std::uint64_t> wallNanos { 0 }, thread { 0 };
    std::atomic<std::uint64_t> runtimeChainA { 0 }, runtimeChainB { 0 }, runtimeRevision { 0 };
    W5PdcStampWire w5Pdc;
    AtomicIntervals intervals;
};

constexpr std::uint32_t timingNamedPosition = 16u, timingRunOrigin = 32u, timingRunStart = 64u,
    timingPastWrap = 128u;

// A PRE callback between two host reports adds no observation; its next report does. A PRE that
// reports every callback, which is every host but a split Pro Tools chunk, always counts.
inline bool preReportCounts (bool named, std::uint16_t reports, std::uint16_t counted) noexcept
{ return ! named || reports != counted; }

struct TimingSnapshot
{
    std::uint64_t sequence = 0; // advances by two for each PRE callback
    std::uint16_t reports = 0;  // PRE's host-reported positions so far; wraps
    std::uint64_t generation = 0;
    std::uint64_t ownerA = 0, ownerB = 0;
    bool active = false, runOrigin = false, runStart = false; // PRE's run (LiveCompareRunOrigin.h)
    TimelineBreak cause = TimelineBreak::unknown; // belongs to this whole PRE generation
    std::int64_t origin = 0;
    BlockClock block;
    LoopAnchor anchor;
};

inline bool readTiming (const TimingHeader& h, TimingSnapshot& result) noexcept
{
    const auto seq = h.sequence.load (std::memory_order_acquire);
    if ((seq & 1u) != 0) return false;
    TimingSnapshot next;
    next.generation = h.generation.load (std::memory_order_relaxed);
    next.ownerA = h.ownerA.load (std::memory_order_relaxed);
    next.ownerB = h.ownerB.load (std::memory_order_relaxed);
    const auto flags = h.flags.load (std::memory_order_relaxed);
    next.active = (flags & 1u) != 0;
    next.block.wallGap = (flags & 8u) != 0;
    next.block.positionInterpolated = (flags & timingNamedPosition) != 0;
    next.block.namedPastWrap = (flags & timingPastWrap) != 0;
    next.reports = static_cast<std::uint16_t> (flags >> 16u);
    next.runOrigin = (flags & timingRunOrigin) != 0;
    next.runStart = (flags & timingRunStart) != 0;
    next.anchor.linearKnown = (flags & 2u) != 0;
    next.anchor.loopKnown = (flags & 4u) != 0;
    const auto cause = (flags >> 8u) & 0xffu;
    next.cause = cause > 0 && cause <= static_cast<std::uint32_t> (TimelineBreak::compensationChanged)
        ? static_cast<TimelineBreak> (cause) : TimelineBreak::unknown;
    const auto proof = h.proof.load (std::memory_order_relaxed);
    next.block.clockBasis = static_cast<std::uint8_t> (proof & 0xffu);
    next.block.clockAuthority = static_cast<std::uint8_t> ((proof >> 8u) & 0xffu);
    next.block.presentationSource = static_cast<std::uint8_t> ((proof >> 16u) & 0xffu);
    next.block.outputPresentationValid = (proof & (1u << 24u)) != 0;
    next.block.runtimeExpired = (proof & (1u << 25u)) != 0;
    next.block.outputPresentationSamples = h.outputPresentation.load (std::memory_order_relaxed);
    next.block.maximumDelaySamples = h.maximumDelay.load (std::memory_order_relaxed);
    next.block.runtimeChainA = h.runtimeChainA.load (std::memory_order_relaxed);
    next.block.runtimeChainB = h.runtimeChainB.load (std::memory_order_relaxed);
    next.block.runtimeRevision = h.runtimeRevision.load (std::memory_order_relaxed);
    next.anchor.intervals = h.intervals.load();
    next.block.w5Pdc = h.w5Pdc.load();
    next.origin = h.origin.load (std::memory_order_relaxed);
    next.anchor.runStart = h.start.load (std::memory_order_relaxed);
    if (! checkedClockSubtract (next.anchor.runStart, next.origin, next.anchor.runProject))
        next.anchor.linearKnown = false;
    next.block.clock = h.clock.load (std::memory_order_relaxed);
    next.block.project = h.project.load (std::memory_order_relaxed);
    next.block.frames = h.frames.load (std::memory_order_relaxed);
    next.block.clockValid = next.block.projectValid = next.block.playing = next.active;
    next.anchor.clock = h.loopClock.load (std::memory_order_relaxed);
    next.anchor.project = h.loopProject.load (std::memory_order_relaxed);
    next.anchor.loopSamples = h.loopSamples.load (std::memory_order_relaxed);
    next.anchor.loop = { next.anchor.loopKnown, next.anchor.loopKnown,
        h.ppq.load (std::memory_order_relaxed), h.loopStart.load (std::memory_order_relaxed),
        h.loopEnd.load (std::memory_order_relaxed), h.bpm.load (std::memory_order_relaxed) };
    next.block.loop = next.anchor.loop;
    next.block.wallNanos = h.wallNanos.load (std::memory_order_relaxed);
    next.block.thread = h.thread.load (std::memory_order_relaxed);
    next.sequence = seq;
    std::atomic_thread_fence (std::memory_order_acquire);
    if (seq != h.sequence.load (std::memory_order_relaxed)) return false;
    result = next;
    return true;
}

// PRE Audio Thread. Always records clock continuity; no input pointer, samples, demand, or gain.
// A stop/gap/missing clock/seek/range or tempo edit fences the old origin immediately.
struct W5Published {
    std::uint64_t ownerA = 0, ownerB = 0, run = 0, sequence = 0;
};

class TimingPublisher
{
public:
    TimelineStep observe (TimingHeader& h, const BlockClock& block, double rate, W5Published* out = nullptr) noexcept
    {
        if (h.sequence.load (std::memory_order_relaxed) == 0)
        {
            timeline.reset();
            havePrevious = false;
        }
        const bool active = block.playing && block.clockValid && block.projectValid && block.frames > 0;
        auto movement = timeline.observe (block, rate);
        if (runOriginClock (block)) run.observe (block, rate);
        const bool runKnown = active && runOriginClock (block) && run.known();
        const auto cycle = logicRender (block) ? LoopCycleReading {} : cycles.observe (block, rate);
        const auto proof = proofWord (block);
        // An absent token exempts only the token and its bound; every other proof item is compared.
        auto compared = block; retainReaperToken (compared, previousBlock);
        adoptFirstReaperToken (previousBlock, compared);
        const bool proofChanged = havePrevious && ! sameClockProof (previousBlock, compared);
        observeReaperIntervals (intervals, previousBlock, block, rate,
            !havePrevious || movement.broken || cycle.changed || proofChanged);
        if (! havePrevious || movement.broken || cycle.changed || proofChanged)
        {
            ++generation;
            generationCause = ! active && movement.cause != TimelineBreak::none ? movement.cause
                : proofChanged ? TimelineBreak::clockProofChanged
                : movement.cause != TimelineBreak::none ? movement.cause : TimelineBreak::unknown;
            linearKnown = loopKnown = false;
            start = block.clock;
        }
        // Origins and anchors come from host reports; a named callback only continues them.
        if (active && ! block.positionInterpolated) ++reports;
        if (active && ! block.loop.active && ! block.positionInterpolated)
        {
            // The timeline has checked the second and all later project movements.
            linearKnown = havePrevious && ! movement.broken
                && checkedClockSubtract (block.clock, block.project, origin);
            loopKnown = false;
        }
        if (active && block.loop.usable (rate) && (! loopKnown || movement.broken) && ! block.positionInterpolated)
        {
            loopClock = block.clock;
            loopProject = block.project;
            loop = block.loop;
            loopKnown = true;
        }
        const auto seq = h.sequence.load (std::memory_order_relaxed);
        h.sequence.store (seq + 1, std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_release);
        h.generation.store (generation, std::memory_order_release); // individual fence for an already-seeded PCM consumer
        h.flags.store ((active ? (1u | (linearKnown ? 2u : 0u) | (loopKnown ? 4u : 0u)) : 0u)
                           | (block.wallGap ? 8u : 0u) | (block.positionInterpolated ? timingNamedPosition : 0u)
                           | (block.namedPastWrap ? timingPastWrap : 0u)
                           | (runKnown ? timingRunOrigin | (run.sawStart() ? timingRunStart : 0u) : 0u)
                           | (static_cast<std::uint32_t> (generationCause) << 8u)
                           | (static_cast<std::uint32_t> (reports) << 16u),
                       std::memory_order_relaxed);
        h.clock.store (block.clock, std::memory_order_relaxed);
        h.project.store (block.project, std::memory_order_relaxed);
        h.frames.store (block.frames, std::memory_order_relaxed);
        h.proof.store (proof, std::memory_order_relaxed);
        h.outputPresentation.store (block.outputPresentationSamples, std::memory_order_relaxed);
        h.maximumDelay.store (block.maximumDelaySamples, std::memory_order_relaxed);
        h.runtimeChainA.store (block.runtimeChainA, std::memory_order_relaxed);
        h.runtimeChainB.store (block.runtimeChainB, std::memory_order_relaxed);
        h.runtimeRevision.store (block.runtimeRevision, std::memory_order_relaxed);
        h.intervals.store (intervals);
        h.w5Pdc.store (block.w5Pdc);
        h.origin.store (runKnown && block.loop.active ? run.origin() : origin, std::memory_order_relaxed);
        h.start.store (start, std::memory_order_relaxed);
        h.loopClock.store (loopClock, std::memory_order_relaxed);
        h.loopProject.store (loopProject, std::memory_order_relaxed);
        h.loopSamples.store (publishedLap (cycle, block.chunkCycleSamples), std::memory_order_relaxed);
        h.ppq.store (loop.ppq, std::memory_order_relaxed);
        h.loopStart.store (loop.start, std::memory_order_relaxed);
        h.loopEnd.store (loop.end, std::memory_order_relaxed);
        h.bpm.store (loop.bpm, std::memory_order_relaxed);
        h.wallNanos.store (block.wallNanos, std::memory_order_relaxed);
        h.thread.store (block.thread, std::memory_order_relaxed);
        h.sequence.store (seq + 2, std::memory_order_release);
        if (out != nullptr && active)
            *out = { h.ownerA.load (std::memory_order_relaxed), h.ownerB.load (std::memory_order_relaxed),
                     generation, seq + 2 };
        havePrevious = active;
        previousBlock = compared;
        // The PCM run and MATCH history must end at the same proof boundary as metadata.
        // A still-continuous render counter cannot carry old samples into a new certificate.
        if ((proofChanged || cycle.changed) && (reaperProcessing (block) || logicRender (block)))
            movement = { true, false, proofChanged ? TimelineBreak::clockProofChanged : TimelineBreak::loopEdited };
        return movement;
    }
private:
    static std::uint32_t proofWord (const BlockClock& block) noexcept
    {
        return std::uint32_t (block.clockBasis)
            | (std::uint32_t (block.clockAuthority) << 8u)
            | (std::uint32_t (block.presentationSource) << 16u)
            | (block.outputPresentationValid ? (1u << 24u) : 0u)
            | (block.runtimeExpired ? (1u << 25u) : 0u);
    }
    LoopTimeline timeline;
    LoopCycleMeter cycles;
    RunOrigin run;
    std::uint64_t generation = 0;
    std::uint16_t reports = 0;
    bool havePrevious = false, linearKnown = false, loopKnown = false;
    BlockClock previousBlock;
    TimelineBreak generationCause = TimelineBreak::unknown;
    std::int64_t origin = 0, start = 0, loopClock = 0, loopProject = 0;
    LoopContext loop;
    LinearIntervals intervals;
};

struct TimingEvidence
{
    bool valid = false;
    std::int64_t k = 0, postClock = 0;
    std::uint64_t preGeneration = 0;
    std::uint64_t ownerA = 0, ownerB = 0;
    std::int64_t loopSamples = 0;
    LoopEntryKind kind = LoopEntryKind::none;
    LoopEntryFailure failure = LoopEntryFailure::none;
    bool resumed = false; // the distance proven before one side's clock went missing, seen to hold again

    // K survives unavailable callback evidence until the observer actually invalidates it.
    // This permits loop continuity, never a new PCM admission or an analysis delta.
    bool hasEstablishedK() const noexcept { return kind != LoopEntryKind::none; }
};

// POST Audio Thread. Linear project joins can be observed without an audition or PCM copy.
// An initial loop may create K only from an explicit host certificate, a documented delay bound,
// or a same-callback render/presentation proof; repeated musical positions alone never create it.
class TimingObserver
{
public:
    explicit TimingObserver (CalibrationProfile profileIn = {}) noexcept : profile (profileIn) {}
    TimingEvidence observe (const TimingSnapshot& pre, const BlockClock& post, double rate,
                            std::int64_t capacity, bool coherent = true,
                            const RunOrigin* postRun = nullptr) noexcept
    {
        if (postRun == nullptr && runOriginClock (post)) run.observe (post, rate);
        const auto& postOriginRun = postRun != nullptr ? *postRun : run;
        const auto reaperLoss = coherent ? reaperContinuity.observe (pre, post) : TimelineBreak::none;
        const bool active = reaperLoss == TimelineBreak::none && pre.active && post.playing && post.clockValid && post.projectValid
            && post.frames > 0 && ! post.afterGap;
        const bool ownerChanged = haveSource && (previous.ownerA != pre.ownerA || previous.ownerB != pre.ownerB);
        const bool sourceChanged = ownerChanged || (haveSource && generation != pre.generation);
        auto comparedPost = post; retainReaperToken (comparedPost, previousPost);
        adoptFirstReaperToken (previousPost, comparedPost);
        const bool postProofChanged = havePostProof && ! sameClockProof (previousPost, comparedPost);
        if (ownerChanged || postProofChanged) heldValid = false;
        if (ownerChanged) runHeld = false; // a clock that went missing for a moment comes back to the same proof
        if (coherent) { previous = pre; generation = pre.generation; haveSource = true; }
        std::int64_t start = 0, preEnd = 0, age = 0;
        const bool addressValid = ! valid
            || (checkedClockSubtract (post.clock, k, start)
                && checkedClockAdd (pre.block.clock, pre.block.frames, preEnd)
                && checkedClockSubtract (preEnd, start, age));
        if (! addressValid) invalidate();
        auto verified = post;
        const bool corroborated = valid && post.loop.active
            && corroborateLoop (pre.anchor, post, start, rate, verified, &pre.block);
        // Cycle and timeline observers must consume the SAME corroborated coordinates.
        // Feeding the raw clamp into the cycle meter would revoke a proven K every wrap.
        const auto cycle = logicRender (post) ? LoopCycleReading {}
            : postCycles.observe (corroborated ? verified : post, rate);
        const auto postCycle = publishedLap (cycle, post.chunkCycleSamples);
        const auto movement = timeline.observe (corroborated ? verified : post, rate,
                                                coherent ? (age > 0 && age < capacity ? age : 0) : lastAge);
        wrapCorroborated = corroborated; wrapProject = verified.project; wrapPpq = verified.loop.ppq;
        if (corroborated && verified.project != post.project) places.tail();
        const bool moved = coherent && (! corroborated || verified.project == post.project) && valid
            && places.refutes (kind, k, pre.anchor, pre.block, pre.reports, post, rate);
        if (! active || sourceChanged || postProofChanged || movement.broken || cycle.changed || moved)
            invalidate();
        // A named position inside an AAX chunk is not an observation; only host reports calibrate.
        const bool preCounts = preReportCounts (pre.block.positionInterpolated, pre.reports, countedReports);
        constexpr auto content = static_cast<std::uint8_t> (ClockAuthority::certifiedContent);
        const bool contentProof = pre.block.clockAuthority == content && post.clockAuthority == content;
        // A report already visible at the discontinuity cannot become the first
        // vote of a new linear or loop calibration just by being read again.
        if (contentProof && coherent && (sourceChanged || postProofChanged || movement.broken || cycle.changed || ! active))
            contentReportAtBoundary = pre.sequence;
        const bool newContentReport = ! contentProof || (pre.sequence != 0
            && pre.sequence != countedContentReport && pre.sequence != contentReportAtBoundary);
        if (coherent && active && ! sourceChanged && ! movement.broken && havePrevious && ! post.positionInterpolated
            && ! post.loop.active && ! pre.anchor.loopKnown && pre.anchor.linearKnown && newContentReport)
        {
            std::int64_t postOrigin = 0, candidate = 0, address = 0;
            std::int64_t addressEnd = 0, availableEnd = 0;
            if (checkedClockSubtract (post.clock, post.project, postOrigin)
                && checkedClockSubtract (postOrigin, pre.origin, candidate)
                && checkedClockSubtract (post.clock, candidate, address)
                && checkedClockAdd (address, post.frames, addressEnd)
                && checkedClockAdd (pre.block.clock, pre.block.frames, availableEnd)
                && address >= pre.anchor.runStart && addressEnd <= availableEnd)
            {
                if (valid && candidate != k && profile.invalidateOnDisagreement) invalidate();
                if (streak == 0 || candidate != last) streak = 1;
                else if (streak < profile.streak && preCounts) ++streak;
                last = candidate;
                countedReports = pre.reports;
                // An ahead-scheduled PRE can cover several POST callbacks
                // with one snapshot. That is one calibration observation, not
                // several independent confirmations of the new origin.
                if (contentProof) countedContentReport = pre.sequence;
                if (streak >= profile.streak)
                { k = candidate; valid = true; kind = LoopEntryKind::linear; }
            }
        }
        LoopEntryFailure failure = LoopEntryFailure::none;
        if (logicRender (post) && (post.loop.active || logicRenderPair (pre.block, post)))
        {
            const bool current = coherent && active && !sourceChanged && !postProofChanged
                && !movement.broken && loopAddressIsCurrent (pre.anchor, pre.block, post, 0, rate, capacity);
            if (current) { k = 0; valid = true; kind = LoopEntryKind::logicPresentation; }
            else { invalidate(); failure = LoopEntryFailure::clockUnavailable; }
        }
        std::int64_t runK = 0;
        const bool runLooks = coherent && active && ! sourceChanged && ! postProofChanged && ! movement.broken
            && havePrevious && post.loop.active && ! valid;
        const bool bothOrigins = runLooks && runDistance (pre, post, postOriginRun, rate, capacity, runK);
        auto place = HeldPlace::unknown;
        if (runLooks && ! bothOrigins && sameHeldPair (pre.block, post))
        { runK = runHeldK; place = heldPlace (pre.anchor, pre.block, post, rate, capacity, runK); }
        if (place == HeldPlace::another) streak = 0;
        if (bothOrigins || place == HeldPlace::same || place == HeldPlace::moved)
        {
            // Both sides saw the same start, or the distance is the one already proven for this pair.
            // One PRE report read again by later POST callbacks is one observation, not several.
            if (streak == 0 || runK != last || candidateKind != LoopEntryKind::linear) streak = 1;
            else if (streak < profile.streak && pre.reports != countedReports) ++streak;
            last = runK; candidateKind = LoopEntryKind::linear; countedReports = pre.reports;
            if (streak >= profile.streak || (bothOrigins && runHeld && runK == runHeldK))
            { k = runK; valid = true; kind = LoopEntryKind::linear; resumed = ! bothOrigins; }
        }
        else if (coherent && active && ! sourceChanged && ! postProofChanged && ! movement.broken
            && !logicRender (post) && havePrevious && post.loop.active && ! valid)
        {
            // The revision names the chain and its delay across a seek. The same proof keeps its K.
            const bool held = heldValid && pre.block.runtimeRevision == heldPre && post.runtimeRevision == heldPost;
            const auto entry = initialLoopCandidate (pre.anchor, pre.block, post, postCycle, rate, capacity,
                                                     held ? &heldK : nullptr);
            failure = entry.failure;
            if (entry.valid && ! post.positionInterpolated && newContentReport)
            {
                if (streak == 0 || entry.k != last || entry.kind != candidateKind) streak = 1;
                else if (streak < profile.streak && preCounts) ++streak;
                last = entry.k;
                candidateKind = entry.kind;
                countedReports = pre.reports;
                if (contentProof) countedContentReport = pre.sequence;
                if (streak >= profile.streak || (held && entry.k == heldK))
                { k = entry.k; valid = true; kind = entry.kind; }
            }
            // With the two on either side of a wrap no distance was looked at, so nothing was refuted.
            else if (! entry.valid && entry.failure != LoopEntryFailure::observingCycle && place != HeldPlace::split)
                streak = 0;
        }
        if (valid && kind == LoopEntryKind::linear && coherent && active && ! sourceChanged)
        { runHeld = true; runHeldK = k; runHeldPre = pre.block; runHeldPost = post; }
        if (valid && kind == LoopEntryKind::reaperBound && reaperRuntimeAge (pre.block, post) > 0)
        { heldValid = true; heldK = k; heldPre = pre.block.runtimeRevision; heldPost = post.runtimeRevision; }
        havePrevious = active;
        previousPost = comparedPost;
        havePostProof = active;
        std::int64_t observedEnd = 0, availableEnd = 0;
        const bool inObservedRange = valid && addressValid && start >= pre.anchor.runStart
            && checkedClockAdd (start, post.frames, observedEnd)
            && checkedClockAdd (pre.block.clock, pre.block.frames, availableEnd)
            && observedEnd <= availableEnd && age <= capacity;
        // On the block that completes calibration, start/age above still use the old state.
        std::int64_t linearStart = 0, linearEnd = 0, linearAvailableEnd = 0, linearAge = 0;
        const bool linearReady = valid && ! post.loop.active && pre.anchor.linearKnown
            // PRE already inside a range POST has not reached: the linear K proven before it holds.
            && (! pre.anchor.loopKnown || kind == LoopEntryKind::linear) && checkedClockSubtract (post.clock, k, linearStart)
            && checkedClockAdd (linearStart, post.frames, linearEnd)
            && checkedClockAdd (pre.block.clock, pre.block.frames, linearAvailableEnd)
            && checkedClockSubtract (linearAvailableEnd, linearStart, linearAge)
            && linearStart >= pre.anchor.runStart && linearEnd <= linearAvailableEnd
            && linearAge <= capacity;
        if (coherent && valid && age > 0 && age < capacity) lastAge = age;
        const bool loopReady = valid && kind != LoopEntryKind::linear
            && loopAddressIsCurrent (pre.anchor, pre.block, post, k, rate, capacity);
        const bool runtimeProof = kind == LoopEntryKind::reaperBound || kind == LoopEntryKind::logicPresentation;
        return { coherent && active && (runtimeProof ? loopReady
                    : (linearReady || loopReady || (corroborated && inObservedRange))),
                 k, post.clock, generation, pre.ownerA, pre.ownerB,
                 postCycle, kind,
                 valid ? LoopEntryFailure::none : failure, valid && resumed };
    }
    // A torn metadata snapshot is not a source discontinuity. Track POST's continuity using the
    // last anchor, but provide NO evidence for this callback. The next coherent PRE generation
    // must still agree. This preserves K through a writer overlap, never through a seek/stop.
    TimingEvidence unavailable (const BlockClock& post, double rate, std::int64_t capacity,
                                const RunOrigin* postRun = nullptr) noexcept
    { return observe (previous, post, rate, capacity, false, postRun); }
    // The coordinates the latest observation's loop proof corroborated for this very block (a host's
    // wrap shape, named as the lap it continues). Another watch of the same callback consumes the
    // SAME coordinates; an uncorroborated block, a seek included, stays as the host reported it.
    BlockClock corroboratedCoordinates (BlockClock block) const noexcept
    {
        if (wrapCorroborated) { block.project = wrapProject; block.loop.ppq = wrapPpq; }
        return block;
    }
    void reset() noexcept { *this = TimingObserver (profile); }
private:
    // The distance the two runs' own first laps give; false when either could be a lap out.
    bool runDistance (const TimingSnapshot& pre, const BlockClock& post, const RunOrigin& postOrigin,
                      double rate, std::int64_t capacity, std::int64_t& distance) const noexcept
    {
        return pre.runOrigin && pre.anchor.loopKnown && ! post.positionInterpolated && postOrigin.known()
            && runOriginPair (pre.block, post)
            && loopRangeSamples (pre.anchor.loop, rate) >= runOriginMinimumSeconds * rate
            && sameRun (pre.block.clock, pre.anchor.runStart, post.clock, postOrigin.startClock(), rate,
                        loopRangeSamples (pre.anchor.loop, rate))
            && sameLap (pre.anchor.runStart, pre.origin, postOrigin.startClock(), postOrigin.origin(),
                        loopRangeSamples (pre.anchor.loop, rate))
            && checkedClockSubtract (postOrigin.origin(), pre.origin, distance)
            && ! presentationContradicts (pre.block, post, distance)
            // The first laps say what the distance was; where the two are now must not say another one.
            && ! PlaceCheck().refutes (LoopEntryKind::linear, distance, pre.anchor, pre.block, pre.reports, post, rate)
            && ((pre.runStart && postOrigin.sawStart())
                || (sameHeldPair (pre.block, post) && distance == runHeldK))
            && loopAddressIsCurrent (pre.anchor, pre.block, post, distance, rate, capacity);
    }
    bool sameHeldPair (const BlockClock& pre, const BlockClock& post) const noexcept
    { return runHeld && sameClockProof (runHeldPre, pre) && sameClockProof (runHeldPost, post); }
    void invalidate() noexcept
    {
        valid = false; streak = 0; havePrevious = false; kind = LoopEntryKind::none; places = {};
        candidateKind = LoopEntryKind::none;
        resumed = false;
        countedContentReport = 0;
    }
    LoopTimeline timeline;
    PlaceCheck places;
    LoopCycleMeter postCycles;
    bool wrapCorroborated = false;
    std::int64_t wrapProject = 0;
    double wrapPpq = 0.0;
    ReaperPairContinuity reaperContinuity;
    CalibrationProfile profile;
    TimingSnapshot previous;
    std::uint64_t generation = 0;
    std::int64_t k = 0, last = 0, lastAge = 0, heldK = 0;
    std::uint64_t heldPre = 0, heldPost = 0;
    int streak = 0;
    std::uint64_t countedContentReport = 0, contentReportAtBoundary = 0;
    std::uint16_t countedReports = 0;
    LoopEntryKind kind = LoopEntryKind::none, candidateKind = LoopEntryKind::none;
    BlockClock previousPost, runHeldPre, runHeldPost;
    RunOrigin run;
    std::int64_t runHeldK = 0;
    bool valid = false, haveSource = false, havePrevious = false, havePostProof = false, heldValid = false,
         runHeld = false, resumed = false;
};
}
