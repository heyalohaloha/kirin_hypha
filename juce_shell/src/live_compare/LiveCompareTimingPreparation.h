#pragma once
#include "../local_blind/CountedPublicationSlot.h"
#include "LiveCompareChainTiming.h"
#include "LiveCompareSharedRing.h"
#include "PairedAnalysisClock.h"
#include "W5Preparation.h"
#include <atomic>
#include <memory>
#include <mutex>

namespace hypha::live_compare
{
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
inline void (*beforeW5PeerCheckForTest) (RingHeader&) = nullptr;
#endif

// Clock preparation has no selection, MATCH, demand, renderer, or output permission. Mapping
// and retirement are non-RT work: the message thread services, a host prepare may retire from
// its own thread, so both hold one lock until the peer is no longer read. The Audio Thread only
// observes a published peer through its reader count and never takes this lock.
class TimingPreparation
{
    struct Peer
    {
        SharedRingMapping mapping;
        TimingObserver observer;
        std::uint64_t authority = 0;
    };
public:
    void service (std::uint64_t pairKey, std::uint32_t rate, std::uint64_t authority)
    {
        const std::lock_guard<std::mutex> owner (control);
        if (const auto current = peers.borrowControl(); current != nullptr && current->authority == authority && current->mapping.key() == pairKey
            && current->mapping.rate() == rate && current->mapping.ring() != nullptr
            && current->mapping.ring()->header.ownerClosed.load (std::memory_order_acquire) == 0) return;
        peers.retire();
        if (! peers.collect() || pairKey == 0 || rate == 0 || (authority & 0xffffffffu) != 0) return;
        auto peer = std::make_unique<Peer>();
        if (! peer->mapping.open (pairKey, rate, false)
            || (peer->mapping.ring()->header.source.load (std::memory_order_acquire) & ringSourceMultiMono) != 0) return;
        peer->authority = authority;
        peers.publish (std::move (peer));
    }

    // The clock-only peer remains independent of W5 selection and its floor.
    void serviceW5 (KirinHypha* engine, unsigned channels, unsigned pid,
                    std::uint64_t ticket, std::uint64_t format)
    {
        const std::lock_guard<std::mutex> guard (control);
        W5Selection next {{}, ticket, format};
        bool valid = false;
        const auto peer = peers.borrowControl();
        if (engine && peer && peer->authority == ticket)
        {
            auto& h = peer->mapping.ring()->header;
            if (channels && h.w5Channels.load (std::memory_order_acquire) == channels
                && h.w5Process.load() == pid && !h.ownerClosed.load())
            {
                KirinW5Locator mapped {};
                std::memcpy (mapped.project, h.w5Project, sizeof h.w5Project);
                std::memcpy (mapped.instance, h.w5Instance, sizeof h.w5Instance);
                valid = kirin_hypha_prepare_w5_binding (engine, &mapped, h.timing.ownerA.load(),
                    h.timing.ownerB.load(), peer->mapping.rate(), channels, 0, &next.binding);
            }
        }
        if (auto old = w5.borrowControl(); valid && old && sameSelection (old->binding, old->ticket, old->format, next)) return;
        w5.retire();
        if (!w5.collect() || !valid) return;
        TimingSnapshot floor;
        if (!readTiming (peer->mapping.ring()->header.timing, floor) || floor.ownerA != next.binding.pre_owner[0]
            || floor.ownerB != next.binding.pre_owner[1]) return;
        // Even a PRE block with no accepted PCM is before this selection. Never back-date a
        // selection to its last successful Watch write or roll the fence forward on refresh.
        next.binding.pre_floor = floor.sequence;
        if (floor.active && checkedClockAdd (floor.block.clock, floor.block.frames, next.floorEnd))
            next.floorGeneration = floor.generation;
        w5.publish (std::make_unique<W5Selection> (next));
    }

    local_blind::CountedPublicationSlot<W5Selection> w5;

    bool hasPeer() const noexcept { return peers.hasPublishedRealtime(); }

    void retire()
    {
        const std::lock_guard<std::mutex> owner (control);
        w5.retire();
        w5.collect();
        initialRequested.store (false, std::memory_order_release);
        peers.retire();
        peers.collect();
    }

    template <class Commit>
    void withCurrentW5Peer (std::uint64_t ticket, const TimingSnapshot& observed, Commit&& commit) noexcept
    {
        peers.withRealtime ([&] (Peer& peer)
        {
            auto* ring = peer.mapping.ring();
            if (peer.authority != ticket || ring == nullptr) return;
           #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
            if (beforeW5PeerCheckForTest) beforeW5PeerCheckForTest (ring->header);
           #endif
            TimingSnapshot current;
            if (readTiming (ring->header.timing, current) && current.active
                && current.ownerA == observed.ownerA && current.ownerB == observed.ownerB
                && observed.generation != 0 && current.generation == observed.generation
                && ring->header.ownerClosed.load (std::memory_order_acquire) == 0)
                commit (ring->header);
        });
    }

    // chain, when given, sees the same snapshot this callback read: the chain timing display
    // takes no reading of its own (LiveCompareChainTiming.h).
    TimingEvidence observe (const BlockClock& block, std::uint32_t rate,
                            std::uint64_t authority, bool eligible,
                            ChainTimingMeter* chain = nullptr, bool* analysisQualified = nullptr,
                            TimingSnapshot* diagnosticSnapshot = nullptr) noexcept
    {
        if (analysisQualified != nullptr) *analysisQualified = false;
        TimingEvidence evidence;
        bool chainSawPre = false;
        // POST's own run outlives the pair: a PRE chosen in a later lap still finds this start.
        if (runOriginClock (block)) run.observe (block, rate);
        peers.withRealtime ([&] (Peer& peer)
        {
            auto* ring = peer.mapping.ring();
            TimingSnapshot snapshot;
            if (! eligible || peer.authority != authority || ring == nullptr
                || ! ring->matches (peer.mapping.key(), rate)
                || ring->header.ownerClosed.load (std::memory_order_acquire) != 0)
            {
                peer.observer.reset();
                return;
            }
            if (! readTiming (ring->header.timing, snapshot))
            {
                evidence = peer.observer.unavailable (block, rate, ringCapacityFrames, &run);
                return;
            }
            if (diagnosticSnapshot != nullptr) *diagnosticSnapshot = snapshot;
            if (chain != nullptr)
            {
                chain->observe (snapshot, block, ring->header.published.load (std::memory_order_acquire));
                chainSawPre = true;
            }
            evidence = peer.observer.observe (snapshot, block, rate, ringCapacityFrames, true, &run);
            if (analysisQualified != nullptr) *analysisQualified = qualifiedAaxPair (snapshot.block, block, evidence)
                || qualifiedVst3Pair (snapshot.block, block, evidence)
                || qualifiedAudioUnitPair (snapshot.block, block, evidence);
        });
        if (chain != nullptr && ! chainSawPre)
            chain->observeWithoutPre (block);
        return evidence;
    }

    // A new explicit session or retained LISTEN/BLIND authority requests fresh adoption.
    // Old proof is discarded; actual PCM/owner checks remain.
    std::atomic<bool> initialRequested { false };
private:
    RunOrigin run; // Audio Thread only
    mutable std::mutex control; // non-RT only: service, retire and hasPeer
    local_blind::CountedPublicationSlot<Peer> peers;
};
}
