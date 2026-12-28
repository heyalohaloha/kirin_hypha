#pragma once
#include "../BeforeAudioWrite.h"
#include "W5LinearRangeProof.h"
#include <array>

namespace hypha::live_compare
{
struct W5Admission {
    KirinAcceptedWatchRange range;
    W5CallbackFacts facts;
};

// One audio producer, one measurement reader. A full lane drops evidence only.
// The reader must discard history through invalidThrough, including already dequeued rows.
struct W5WatchLane {
    static constexpr unsigned capacity = 128;
   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    // Test witness for the stage-3 generic Watch fence, not a second product reader.
    std::array<W5Admission, capacity> rows {};
    std::atomic<unsigned> write { 0 }, read { 0 };
    bool pop (W5Admission& out) noexcept {
        const auto r = read.load (std::memory_order_relaxed);
        if (r == write.load (std::memory_order_acquire)) return false;
        out = rows[r % capacity];
        read.store (r + 1, std::memory_order_release);
        if (out.range.callback_id > invalidThrough.load (std::memory_order_acquire)) return true;
        out = {};
        return false;
    }
   #endif
    // Also fenced by production callbacks that do not enter the reservation.
    std::atomic<std::uint64_t> invalidThrough { 0 };
    std::atomic<std::uint64_t> linearCurrentGeneration { 0 };
    std::atomic<std::uint64_t> linearCurrentHostReset { 0 }, linearAcceptedControl { 0 };
    std::atomic<std::uint64_t> currentPdcControl { 0 };
    unsigned acceptedOffset = 0, acceptedFrames = 0;
    KirinAcceptedWatchRange range {};
    BeforeAudioWrite release; // audio-only, installed only within the synchronous Rust call
    KirinWatchSupply supply = nullptr;
    W5PreContinuity preContinuity;
    W5LinearPreTracker linearPre;

    template<class BeforePcm>
    void finish (W5CallbackFacts* facts, const KirinW5MeterReceipt* receipt, BeforePcm beforePcm) noexcept {
        if (!release.call) return;
        const bool named = facts && facts->callbackId == range.callback_id && range.capture_epoch
            && range.ring_incarnation != UINT64_MAX && range.end_sample != UINT64_MAX
            && range.first_sample < range.end_sample;
        const bool admitted = named && receipt && supply && supply (release.context, receipt);
       #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
        const auto w = write.load (std::memory_order_relaxed);
        if (named && w - read.load (std::memory_order_acquire) < capacity) {
            facts->span.ringIncarnation = range.ring_incarnation;
            rows[w % capacity] = { range, *facts };
            write.store (w + 1, std::memory_order_release);
        } else {
            invalidThrough.store (range.callback_id, std::memory_order_release);
        }
       #endif
        if (admitted && receipt->post_pdc_generation) {
            linearCurrentHostReset.store (facts->hostReset, std::memory_order_relaxed);
            linearAcceptedControl.store (facts->local.w5Pdc.control, std::memory_order_relaxed);
        }
        linearCurrentGeneration.store (admitted ? receipt->post_pdc_generation : 0, std::memory_order_release);
        beforePcm (admitted);
        const auto flush = release;
        release = {};
        supply = nullptr;
        flush();
    }
    void finish (W5CallbackFacts* facts = nullptr, const KirinW5MeterReceipt* receipt = nullptr) noexcept {
        finish (facts, receipt, [] (bool) {});
    }
    BeforeAudioWrite beforeOutput() noexcept {
        return release.call ? BeforeAudioWrite { this, [] (void* p) {
            static_cast<W5WatchLane*>(p)->finish();
        } } : BeforeAudioWrite {};
    }
};

template <class State>
void finishW5Pre (State& state, Ring& ring, int channels) noexcept {
    auto& facts = state.w5Facts;
    auto& h = ring.header;
    const bool ordinary = !h.ownerClosed.load() && !h.demand.load() && !h.candidate.readers.load()
        && h.w5Channels.load() == static_cast<unsigned> (channels)
        && !state.candidate.receiver.hasPublishedRealtime() && !state.authority.restoring();
    auto& lane = state.w5Watch;
    const auto& range = lane.range;
    const auto part = ordinary && facts.publisher.sequence && facts.publisher.run == facts.span.run
        ? w5AcceptedPart (facts, range, static_cast<unsigned> (channels), lane.acceptedOffset, lane.acceptedFrames)
        : std::nullopt;
    const bool whole = part && lane.acceptedOffset == 0 && part->end == facts.processingEnd;
    const bool linear = part && facts.local.w5Pdc.valid() && !facts.local.loop.active
        && facts.hostReset == state.hostResetGeneration.load (std::memory_order_acquire)
        && facts.local.w5Pdc.control == h.w5CurrentControl.load (std::memory_order_acquire);
    const KirinW5MeterReceipt receipt {
        {}, { facts.publisher.ownerA, facts.publisher.ownerB }, facts.publisher.run,
        facts.span.run, facts.span.clockRevision, facts.span.formatGeneration, 0,
        part ? part->project : 0, part ? part->start : 0,
        h.sampleRate.load (std::memory_order_acquire), static_cast<unsigned> (channels),
        linear ? facts.local.w5Pdc.generation : 0, 0
    };
    lane.finish (whole || linear ? &facts : nullptr, &receipt, [&] (bool accepted) {
        if (accepted && whole) lane.preContinuity.observe (facts, range);
        else lane.preContinuity = {};
        if (accepted && linear) lane.linearPre.accept (facts, range, *part);
        else lane.linearPre = {};
        h.w5Coverage.store (lane.preContinuity.coverage);
        h.w5LinearCoverage.store (lane.linearPre.coverage);
    });
}

template <class State>
void finishW5Post (State& state, const KirinHypha* engine, int channels, bool ordinary) noexcept {
    auto& facts = state.w5Facts;
    if (ordinary && facts.callbackId == state.w5Watch.range.callback_id)
        state.preparation.w5.withRealtime ([&] (const W5Selection& selected) {
            const auto& b = selected.binding;
            if (selected.ticket == state.authority.ticket() && selected.format == facts.span.formatGeneration
                && b.channels == static_cast<unsigned> (channels) && facts.peerSnapshot.active
                && facts.timing.valid && selected.ticket == facts.selection.ticket
                && kirin_hypha_w5_admits (engine, &facts.selection.binding, &b, facts.peerSnapshot.ownerA,
                                         facts.peerSnapshot.ownerB, facts.peerSnapshot.sequence)) {
                state.preparation.withCurrentW5Peer (selected.ticket, facts.peerSnapshot, [&] (const RingHeader& peer) {
                    // Generic Watch acceptance is not a proved PRE interval. Consumers must
                    // treat a zero provenPre.generation as no W5 evidence.
                    const auto part = w5AcceptedPart (facts, state.w5Watch.range,
                        static_cast<unsigned> (channels), state.w5Watch.acceptedOffset, state.w5Watch.acceptedFrames);
                    const bool whole = part && state.w5Watch.acceptedOffset == 0 && part->end == facts.processingEnd;
                    const auto linear = part ? proveW5LinearPost (facts, selected, *part, peer) : std::nullopt;
                    facts.provenPre = linear ? linear->interval : whole ? proveW5Post (facts, selected, peer) : KirinW5PreInterval {};
                    // The POST restore fence can advance during the PRE recheck.
                    if (!kirin_hypha_w5_admits (engine, &facts.selection.binding, &b, facts.peerSnapshot.ownerA,
                                              facts.peerSnapshot.ownerB, facts.peerSnapshot.sequence)
                        || selected.ticket != state.authority.ticket()
                        || (linear && (peer.timing.sequence.load (std::memory_order_acquire) != facts.peerSnapshot.sequence
                                      || peer.w5CurrentControl.load (std::memory_order_acquire) != linear->pdc.pre.control
                                      || state.w5Watch.currentPdcControl.load (std::memory_order_acquire) != linear->pdc.post.control
                                      || peer.ownerClosed.load (std::memory_order_acquire) != 0
                                      || facts.hostReset != state.hostResetGeneration.load (std::memory_order_acquire)))) return;
                    facts.selection = selected;
                    const KirinW5MeterReceipt receipt {
                        b, { facts.peerSnapshot.ownerA, facts.peerSnapshot.ownerB }, facts.provenPre.generation,
                        facts.span.run, facts.span.clockRevision, facts.span.formatGeneration, selected.ticket,
                        part ? part->project : facts.projectReading.start, facts.provenPre.start, b.rate, b.channels,
                        linear ? linear->pdc.pre.generation : 0, linear ? linear->pdc.post.generation : 0
                    };
                    state.w5Watch.finish (&facts, facts.provenPre.generation ? &receipt : nullptr);
                });
            }
        });
    state.w5Watch.finish();
}

struct W5Work {
    W5WatchLane& lane;
    BeforeAudioWrite compare;
    unsigned offset = 0, frames = 0;
    bool ran = false;
    static void run (void* p, KirinAcceptedWatchRange range, KirinWatchFlush flush,
                     KirinWatchSupply supply, void* cookie) noexcept {
        auto& work = *static_cast<W5Work*>(p);
        work.lane.range = range;
        work.lane.acceptedOffset = work.offset; work.lane.acceptedFrames = work.frames;
        work.lane.release = { cookie, flush };
        work.lane.supply = supply;
        work.ran = true;
        work.compare();
        work.lane.finish();
    }
};
}
