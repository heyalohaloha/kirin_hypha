#pragma once
#include "../HostProcessClock.h"
#include "CertifiedProjectAnalysisClock.h"
#include "W5Preparation.h"

namespace hypha::live_compare
{
struct W5LocalSpan {
    std::uint64_t ringIncarnation = 0, run = 0, clockRevision = 0, formatGeneration = 0;
};
struct W5CallbackFacts {
    std::uint64_t callbackId = 0, hostReset = 0;
    std::int64_t rawProject = 0, processingEnd = 0;
    AnalysisClockReading projectReading;
    BlockClock local;
    W5LocalSpan span;
    W5Published publisher;
    TimingEvidence timing;
    TimingSnapshot peerSnapshot;
    W5Selection selection;
    KirinW5PreInterval provenPre {};
};

inline W5CallbackFacts makeW5LocalFacts (const HostProcessClock& raw, const BlockClock& block,
    AnalysisClockReading reading, std::uint64_t id, std::uint64_t run, std::uint64_t format,
    std::uint64_t hostReset = 0) noexcept
{
    W5CallbackFacts facts;
    if (!raw.hasPosition || raw.clockSource != KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE
        || !reading.valid || !reading.revision || reading.start != raw.positionSamples
        || block.project != reading.start || !block.projectValid || block.positionInterpolated
        || !reaperProcessing (block) || !block.clockValid || !block.playing || block.afterGap
        || block.wallGap || block.transportRestart || block.frames <= 0 || !id || !run || !format
        || !checkedClockAdd (block.clock, block.frames, facts.processingEnd)) return {};
    facts.callbackId = id;
    facts.hostReset = hostReset;
    facts.rawProject = raw.positionSamples;
    facts.projectReading = reading;
    facts.local = block;
    facts.span = { 0, run, reading.revision, format };
    return facts;
}

// PRE-only continuity, with no lifetime beyond the current ring/epoch/timing run.
struct W5PreContinuity {
    KirinW5PreCoverage coverage {};
    KirinAcceptedWatchRange range {};
    W5LocalSpan span {};

    void observe (const W5CallbackFacts& facts, const KirinAcceptedWatchRange& accepted) noexcept {
        const auto& pub = facts.publisher;
        const bool contiguous = pub.sequence >= 2 && coverage.last_serial == pub.sequence - 2
            && coverage.owner[0] == pub.ownerA && coverage.owner[1] == pub.ownerB
            && coverage.generation == pub.run && coverage.end == facts.local.clock
            && accepted.first_sample == range.end_sample && accepted.ring_incarnation == range.ring_incarnation
            && accepted.capture_epoch == range.capture_epoch && span.clockRevision == facts.span.clockRevision
            && span.formatGeneration == facts.span.formatGeneration;
        coverage = { { pub.ownerA, pub.ownerB }, pub.run,
            contiguous ? coverage.first_serial : pub.sequence, pub.sequence,
            contiguous ? coverage.start : facts.local.clock, facts.processingEnd };
        range = accepted;
        span = facts.span;
    }
};

inline KirinW5PreInterval proveW5Post (const W5CallbackFacts& facts, const W5Selection& selected,
                                     const RingHeader& h) noexcept
{
    const auto& timing = facts.timing;
    const auto& pre = facts.peerSnapshot;
    if (!timing.valid || timing.kind != LoopEntryKind::reaperBound || timing.postClock != facts.local.clock
        || !facts.local.maximumDelaySamples || pre.block.runtimeExpired || facts.local.runtimeExpired
        || timing.preGeneration != pre.generation || timing.ownerA != pre.ownerA || timing.ownerB != pre.ownerB)
        return {};
    KirinW5PreCoverage coverage {};
    std::int64_t expected = 0, mapped = 0, end = 0;
    if (!h.w5Coverage.read (coverage) || !checkedClockSubtract (timing.postClock, timing.k, expected)
        || !reaperProvenAddress (pre.anchor, pre.block, facts.local, selected.binding.rate, ringCapacityFrames, mapped)
        || mapped != expected || !checkedClockAdd (mapped, facts.local.frames, end)) return {};
    const KirinW5PreInterval interval {
        pre.generation, pre.sequence, selected.floorGeneration, selected.floorEnd, mapped, end
    };
    return kirin_hypha_w5_covers_pre (&selected.binding, &coverage, &interval)
            && h.timing.sequence.load (std::memory_order_acquire) == pre.sequence
            && h.ownerClosed.load (std::memory_order_acquire) == 0 ? interval : KirinW5PreInterval {};
}

inline AnalysisClockReading observeProjectAnalysis (CertifiedProjectAnalysisClock& observer,
    BlockClock block, const HostProcessClock& raw, double rate, bool usable, bool gap) noexcept
{
    block.runtimeChainA = block.runtimeChainB = block.runtimeRevision = 0;
    block.maximumDelaySamples = 0;
    block.w5Pdc = {};
    block.afterGap = gap;
    block.projectValid = raw.hasPosition && raw.clockSource == KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
    return observer.observe (block, rate, usable);
}
}
