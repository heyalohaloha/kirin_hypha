#pragma once
#include "W5CallbackFacts.h"
#include <limits>
#include <optional>

namespace hypha::live_compare
{
struct W5AcceptedPart
{
    std::int64_t start = 0, end = 0, project = 0, projectEnd = 0;
};

inline std::optional<W5AcceptedPart> w5AcceptedPart (const W5CallbackFacts& f,
    const KirinAcceptedWatchRange& pcm, unsigned channels, unsigned offset, unsigned frames) noexcept
{
    if (!f.callbackId || !f.span.run || !f.span.clockRevision || !f.span.formatGeneration
        || !f.projectReading.valid || f.projectReading.revision != f.span.clockRevision
        || f.rawProject != f.projectReading.start || f.rawProject != f.local.project
        || pcm.callback_id != f.callbackId || !pcm.ring_incarnation || !pcm.capture_epoch
        || pcm.ring_incarnation == std::numeric_limits<std::uint64_t>::max() || pcm.end_sample == std::numeric_limits<std::uint64_t>::max()
        || pcm.first_sample >= pcm.end_sample || f.local.frames <= 0 || channels < 1 || channels > 2 || !frames
        || offset > static_cast<unsigned> (f.local.frames) || frames > static_cast<unsigned> (f.local.frames) - offset
        || (pcm.first_sample % channels) || pcm.end_sample - pcm.first_sample != static_cast<std::uint64_t> (frames) * channels)
        return std::nullopt;
    W5AcceptedPart p;
    if (!checkedClockAdd (f.local.clock, offset, p.start) || !checkedClockAdd (p.start, frames, p.end)
        || p.end > f.processingEnd || !checkedClockAdd (f.rawProject, offset, p.project)
        || !checkedClockAdd (p.project, frames, p.projectEnd)) return std::nullopt;
    return p;
}

struct W5LinearPreTracker
{
    W5LinearPreCoverage coverage;
    KirinAcceptedWatchRange last {};

    // Called only when sideband admission succeeded for the same PCM reservation. A missing
    // callback or evidence overflow clears both this range and its published authority.
    void accept (const W5CallbackFacts& f, const KirinAcceptedWatchRange& pcm, const W5AcceptedPart& p) noexcept
    {
        const auto& id = f.publisher;
        const auto& stamp = f.local.w5Pdc;
        const auto& c = coverage;
        if (!id.ownerA || !id.ownerB || !id.run || !id.sequence || id.run != f.span.run || !stamp.valid())
        { *this = {}; return; }
        const bool extend = id.sequence >= 2 && c.accepted.last_serial == id.sequence - 2
            && c.accepted.owner[0] == id.ownerA && c.accepted.owner[1] == id.ownerB && c.accepted.generation == id.run
            && c.accepted.end == p.start && c.projectEnd == p.project && c.pdc.sameRole (stamp)
            && stamp.serial > c.pdc.serial && pcm.callback_id - 1 == last.callback_id
            && pcm.first_sample == last.end_sample && pcm.ring_incarnation == c.ring && pcm.capture_epoch == c.capture
            && c.clockRevision == f.span.clockRevision && c.format == f.span.formatGeneration;
        coverage = { { { id.ownerA, id.ownerB }, id.run, extend ? c.accepted.first_serial : id.sequence,
            id.sequence, extend ? c.accepted.start : p.start, p.end }, stamp,
            extend ? c.projectStart : p.project, p.projectEnd, pcm.ring_incarnation, pcm.capture_epoch,
            f.span.clockRevision, f.span.formatGeneration };
        last = pcm;
    }
};

struct W5LinearPostReceipt
{
    KirinW5PreInterval interval;
    W5PdcPair pdc;
};

inline std::optional<W5LinearPostReceipt> proveW5LinearPost (const W5CallbackFacts& facts,
    const W5Selection& selected, const W5AcceptedPart& pcm, const RingHeader& h) noexcept
{
    const auto& timing = facts.timing;
    const auto& pre = facts.peerSnapshot;
    const auto pdc = W5PdcPair { pre.block.w5Pdc, facts.local.w5Pdc };
    if (!pre.active || !timing.valid || timing.kind != LoopEntryKind::linear || timing.postClock != facts.local.clock
        || timing.preGeneration != pre.generation || timing.ownerA != pre.ownerA || timing.ownerB != pre.ownerB
        || !pdc.valid() || h.w5CurrentControl.load (std::memory_order_acquire) != pdc.pre.control)
        return std::nullopt;
    const auto coverage = h.w5LinearCoverage.read();
    if (!coverage || !coverage->pdc.sameRole (pdc.pre) || coverage->pdc.serial != pdc.pre.serial
        || !coverage->ring || !coverage->capture || !coverage->clockRevision || !coverage->format) return std::nullopt;
    std::int64_t whole = 0, expected = 0, offset = 0, start = 0, end = 0, count = 0, mappedProject = 0;
    std::int64_t clockOffset = 0;
    if (!reaperLinearUniqueAddress (pre.anchor, pre.block, facts.local, ringCapacityFrames, whole)
        || !checkedClockSubtract (timing.postClock, timing.k, expected) || expected != whole
        || !checkedClockSubtract (pcm.start, facts.local.clock, offset)
        || !checkedClockSubtract (pcm.end, pcm.start, count) || count <= 0
        || !checkedClockAdd (whole, offset, start) || !checkedClockAdd (start, count, end)
        || !checkedClockSubtract (start, coverage->accepted.start, clockOffset)
        || !checkedClockAdd (coverage->projectStart, clockOffset, mappedProject) || mappedProject != pcm.project
        || pcm.projectEnd > coverage->projectEnd) return std::nullopt;
    const KirinW5PreInterval match { pre.generation, pre.sequence, selected.floorGeneration, selected.floorEnd, start, end };
    if (!kirin_hypha_w5_covers_pre (&selected.binding, &coverage->accepted, &match)
        || h.timing.sequence.load (std::memory_order_acquire) != pre.sequence
        || h.ownerClosed.load (std::memory_order_acquire) != 0) return std::nullopt;
    return W5LinearPostReceipt { match, pdc };
}
}
