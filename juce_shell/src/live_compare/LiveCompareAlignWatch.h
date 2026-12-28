#pragma once
#include "LiveCompareAlignScope.h"

namespace hypha::live_compare
{
static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
#ifdef KIRIN_ALIGN_WATCH_TEST
inline void (*betweenAlignWatchLoadsForTest)() = nullptr;
inline void (*betweenAlignWatchStoresForTest)() = nullptr;
#endif
// One owner, one Audio Thread. The two lanes keep independent proofs; a
// reservation ID is never recycled during this object's lifetime.
class AlignWatch
{
public:
    enum Receipt : std::uint64_t { takeover = 1, releaseProof = 2 };
    struct Snapshot { std::uint64_t next, kept; };
    static std::int64_t frames (std::uint64_t word) noexcept { return static_cast<std::int64_t> (word & mask); }
    Snapshot snapshot() const noexcept
    {
        const auto n = nextWord.load();
       #ifdef KIRIN_ALIGN_WATCH_TEST
        if (betweenAlignWatchLoadsForTest) betweenAlignWatchLoadsForTest();
       #endif
        return { n, keptWord.load() };
    }
    // Audio Thread: bind a proof only to the exact reservation observed for
    // this block. A busy publication may finish later, but a later arm may
    // never inherit a proof from a block that predates its reservation.
    void notify (std::uint64_t value, const AlignScope& scope, Receipt kind, std::uint64_t revision = 0) noexcept
    {
        if (value == 0) return;
        const auto lane = laneOf (value);
        const auto proof = slots[lane].peek (value, scope, revision);
        if (proof.whole)
        {
            if (proof.matching) mark (value, kind);
            return;
        }
        if (proof.tag != 0 && proof.matching)
        {
            auto& waiting = deferred[lane][kind == takeover ? 0 : 1];
            if (waiting.tag != proof.tag) waiting = {value, proof.tag, revision, scope};
            if (kind == takeover) pendingTakeover.store (true, std::memory_order_release);
        }
    }
    void retryProofs() noexcept
    {
        for (std::size_t lane = 0; lane < 2; ++lane)
            for (std::size_t reason = 0; reason < 2; ++reason)
            {
                auto& waiting = deferred[lane][reason];
                if (waiting.tag == 0) continue;
                const auto proof = slots[lane].peek (waiting.word, waiting.scope, waiting.revision);
                if (proof.tag == waiting.tag && ! proof.whole) continue;
                if (proof.tag == waiting.tag && proof.matching)
                    mark (waiting.word, reason == 0 ? takeover : releaseProof);
                waiting = {};
            }
        pendingTakeover.store (deferred[0][0].tag != 0 || deferred[1][0].tag != 0, std::memory_order_release);
    }
    bool takeoverInFlight() const noexcept { return pendingTakeover.load (std::memory_order_acquire); }
    void release (const AlignScope& scope, std::uint64_t revision) noexcept
    {
        const auto amounts = snapshot();
        notify (amounts.next, scope, releaseProof, revision);
        if (amounts.kept != amounts.next) notify (amounts.kept, scope, releaseProof, revision);
    }
    // Legacy target-specific unit probes; the real clock always supplies scope.
    void record (std::uint64_t value) noexcept { notify (value, {}, takeover); }

    // Owner Thread. Reserve next before exposing its payload, without
    // touching the current kept lane.
    void watchNext (std::int64_t amount, AlignScope scope = {}, std::uint64_t measured = 0) noexcept
    {
        pending = bounded (amount);
        pendingId = pending == 0 ? 0 : identity();
        pendingLane = keptLane ^ 1u;
        pendingScope = scope; pendingMeasured = measured;
        if (pendingId == 0) { pending = 0; nextWord.store (0); return; }
        if (! publish (nextWord, pending, pendingLane, pendingId, scope, measured))
        { pending = 0; pendingId = 0; nextWord.store (0); }
    }
    void watchKept (std::int64_t amount, AlignScope scope = {}, std::uint64_t measured = 0) noexcept
    {
        auto value = bounded (amount);
        if (value != 0 && pending == value && pendingScope == scope && pendingMeasured == measured)
        {
            keptId = pendingId; keptLane = pendingLane;
            keptWord.store (word (value, keptLane, keptId)); // carry the same cell and its proofs
        }
        else if (value != 0)
        {
            const auto id = identity();
            const auto lane = keptLane ^ 1u;
            if (id != 0 && publish (keptWord, value, lane, id, scope, measured)) { keptId = id; keptLane = lane; }
            else value = 0;
        }
        if (value == 0) { keptId = 0; keptWord.store (0); }
        kept = value; keptScope = scope; keptMeasured = measured; pending = 0; pendingId = 0;
       #ifdef KIRIN_ALIGN_WATCH_TEST
        if (betweenAlignWatchStoresForTest) betweenAlignWatchStoresForTest();
       #endif
        nextWord.store (0);
    }
    // The same accepted correction crosses a proven restart. Re-publish only
    // its scope; the ID and already recorded receipt remain in the same cell.
    void moveKeptScope (const AlignScope& before, const AlignScope& after) noexcept
    {
        if (keptId == 0 || ! (keptScope == before)) return;
        const auto value = word (kept, keptLane, keptId);
        auto& slot = slots[keptLane];
        if (! slot.begin()) return;
        slot.prepare (value, after, keptMeasured);
        slot.publish();
        keptScope = after;
    }
    std::int64_t takenOver (AlignScope scope = {}) noexcept { return take (scope, takeover) ? kept : 0; }
    bool takeReleased (const AlignScope& scope) noexcept { return take (scope, releaseProof); }
   #ifdef KIRIN_ALIGN_WATCH_TEST
    void identityNearLimitForTest() noexcept { lastId = (std::uint64_t { 1 } << 39) - 2; }
   #endif
private:
    static constexpr std::uint64_t mask = (std::uint64_t { 1 } << 24) - 1;
    static std::int64_t bounded (std::int64_t f) noexcept { return f > 0 && static_cast<std::uint64_t> (f) <= mask ? f : 0; }
    static std::uint64_t laneOf (std::uint64_t value) noexcept { return (value >> 24) & 1u; }
    static std::uint64_t word (std::int64_t amount, std::uint64_t lane, std::uint64_t id) noexcept
    { return (id << 25) | (lane << 24) | static_cast<std::uint64_t> (amount); }
    std::uint64_t identity() noexcept { return lastId < ((std::uint64_t { 1 } << 39) - 1) ? ++lastId : 0; }
    bool publish (std::atomic<std::uint64_t>& pointer, std::int64_t amount, std::uint64_t lane,
                  std::uint64_t id, const AlignScope& scope, std::uint64_t measured) noexcept
    {
        const auto value = word (amount, lane, id);
        if (! slots[lane].begin()) return false;
        cells[lane].store (id << 2);
        slots[lane].prepare (value, scope, measured);
        pointer.store (value);
        slots[lane].publish();
        return true;
    }
    void mark (std::uint64_t value, Receipt reason) noexcept
    {
        auto& cell = cells[laneOf (value)];
        const auto id = value >> 25;
        auto seen = cell.load();
        for (int attempt = 0; attempt < 2 && (seen >> 2) == id && (seen & reason) == 0; ++attempt)
            if (cell.compare_exchange_strong (seen, seen | reason)) return;
    }
    bool take (const AlignScope& scope, Receipt reason) noexcept
    {
        if (keptId == 0 || ! (keptScope == scope)) return false;
        auto& cell = cells[keptLane];
        auto seen = cell.load();
        return (seen >> 2) == keptId && (seen & reason) != 0
            && cell.compare_exchange_strong (seen, seen & ~static_cast<std::uint64_t> (reason));
    }
    struct Deferred { std::uint64_t word = 0, tag = 0, revision = 0; AlignScope scope; };
    Deferred deferred[2][2]; // Audio Thread only,
    AlignScopeSlot slots[2];
    std::atomic<bool> pendingTakeover { false };
    std::atomic<std::uint64_t> nextWord { 0 }, keptWord { 0 }, cells[2] { { 0 }, { 0 } };
    std::int64_t kept = 0, pending = 0; // owner only
    std::uint64_t keptId = 0, pendingId = 0, lastId = 0, keptLane = 0, pendingLane = 1;
    std::uint64_t keptMeasured = 0, pendingMeasured = 0;
    AlignScope keptScope, pendingScope;
};
}
