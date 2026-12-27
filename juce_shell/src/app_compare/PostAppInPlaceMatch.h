#pragma once
#include "PostHelperRefControl.h"
#include <atomic>

namespace hypha::app_compare
{
constexpr bool offersInPlaceMatch (const PostAppSnapshot& view) noexcept
{
    using Phase = PostAppSnapshot::Phase;
    return view.twoMix && view.hostLive && view.generation != 0 && view.selectedPid > 1
        && (view.phase == Phase::matching || view.phase == Phase::listening) && view.matchPercent == 100
        && view.appFrameReceived && view.appSignal && ! view.rematchQueued && ! view.rematchWaitsForDaw && ! view.rematchMeasuring
        && ! showsAppReturnPending (view);
}

enum class CompareMenuAction { none, matchCurrent, chooseDifferent, end };
constexpr CompareMenuAction compareMenuAction (const PostAppSnapshot& current, int item,
    std::uint64_t shownGeneration, std::int64_t shownPid) noexcept
{
    using Phase = PostAppSnapshot::Phase;
    if (! shownGeneration || current.generation != shownGeneration
        || current.phase == Phase::hidden || current.phase == Phase::idle
        || current.phase == Phase::recovering || current.phase == Phase::unavailable)
        return CompareMenuAction::none;
    if (item == 2) return CompareMenuAction::end;
    if (! current.twoMix || showsAppReturnPending (current)) return CompareMenuAction::none;
    // A menu opened for another selection must not start a new replacement.
    // END above remains generation-bound so returning to DAW is always possible.
    if (item == 1) return current.selectedPid == shownPid
        ? CompareMenuAction::chooseDifferent : CompareMenuAction::none;
    if (item == 4 && current.selectedPid == shownPid && offersInPlaceMatch (current))
        return CompareMenuAction::matchCurrent;
    return CompareMenuAction::none;
}

// Press-time measurement evidence from already accepted packets only. This
// age check never authorizes a packet or extends the normal receiver deadline.
class RecentMatchInput final
{
public:
    void reset (std::uint64_t age) noexcept
    {
        revision.store (0);
        capture.store (0);
        maxAge.store (age);
    }
    void publish (std::uint64_t next, std::uint64_t captured) noexcept
    {
        revision.store (0);
        capture.store (captured);
        revision.store (next);
    }
    bool fresh (std::uint64_t current, std::uint64_t now) const noexcept
    {
        if (! current || current != revision.load()) return false;
        const auto seen = capture.load();
        const auto age = maxAge.load();
        return seen != 0 && age != 0 && now >= seen && now - seen <= age && current == revision.load();
    }
private:
    std::atomic<std::uint64_t> revision {0}, capture {0}, maxAge {0};
};

// Measurement only. A rematch press never discards the standing match, and never changes what is heard:
//   DAW stopped, silent or too quiet, APP silent, host output missing .... kept, still waiting
//   one accepted DAW interval ........................................... kept and still playing, counting starts
//   ten seconds of both sides ........................................... replaced, in one glide of the volume
//   DAW button (A), END, another APP, TRACK ............................. kept, the press is cancelled
//   DAW disconnect, format change (a new route) ......................... reset with the route
// One word holds the route, the press and how far it has come. Whoever changes the word first (the press, the DAW
// button, the first accepted interval) decides, and every reader sees one of those outcomes, never a mixture.
// These markers refer to a route which has already received
// its normal input. They cannot create, resume or reauthorize a capture.
struct ExistingMatchTurn
{
    enum class Phase : unsigned { none, waiting, measuring, cancelled, finished };
    struct View
    {
        unsigned press = 0;
        Phase phase = Phase::none;
        bool waiting() const noexcept { return phase == Phase::waiting; }
        bool measuring() const noexcept { return phase == Phase::measuring; }
        // The press that a pair written now belongs to. 0: none, it is part of the first match.
        unsigned pairOf() const noexcept { return waiting() || measuring() ? press : 0; }
    };
    View view (std::uint64_t generation) const noexcept
    {
        const auto now = word.load (std::memory_order_acquire);
        return of (now, generation) ? View { pressOf (now), phaseOf (now) } : View {};
    }
    // Message thread. False: a press of this route waits or is measured already.
    bool begin (std::uint64_t generation) noexcept
    {
        if (! generation) return false;
        auto now = word.load (std::memory_order_acquire);
        do
        {
            if (of (now, generation) && (phaseOf (now) == Phase::waiting || phaseOf (now) == Phase::measuring)) return false;
        }
        while (! word.compare_exchange_weak (now, pack (generation, nextPress (now), Phase::waiting), std::memory_order_acq_rel, std::memory_order_acquire));
        return true;
    }
    // False: nothing waits or is measured, or the new match was published before this.
    bool cancel (std::uint64_t generation) noexcept
    {
        auto now = word.load (std::memory_order_acquire);
        while (of (now, generation) && (phaseOf (now) == Phase::waiting || phaseOf (now) == Phase::measuring))
            if (move (now, Phase::cancelled)) return true;
        return false;
    }
    // Worker, at the first accepted interval of that press. False: it was cancelled, or pressed again, before this.
    bool commit (std::uint64_t generation, unsigned press) noexcept
    {
        auto now = word.load (std::memory_order_acquire);
        while (of (now, generation) && pressOf (now) == press && phaseOf (now) == Phase::waiting)
            if (move (now, Phase::measuring)) return true;
        return false;
    }
    // Worker, right before the new match is published. False: that press was cancelled first, and its match is not used.
    bool finish (std::uint64_t generation, unsigned press) noexcept
    {
        auto now = word.load (std::memory_order_acquire);
        while (of (now, generation) && pressOf (now) == press && phaseOf (now) == Phase::measuring)
            if (move (now, Phase::finished)) return true;
        return false;
    }
    // The comparison is left: a press that waits or is measured is cancelled.
    void leave() noexcept
    {
        auto now = word.load (std::memory_order_acquire);
        while ((phaseOf (now) == Phase::waiting || phaseOf (now) == Phase::measuring) && ! move (now, Phase::cancelled)) {}
    }
    void reset() noexcept // a new route; the count of presses goes on, so no pair is taken for a later press
    {
        auto now = word.load (std::memory_order_acquire);
        while (! word.compare_exchange_weak (now, pack (0, pressOf (now), Phase::none), std::memory_order_acq_rel, std::memory_order_acquire)) {}
    }
private:
    // Routes are counted up one by one: their low 32 bits tell them apart.
    static constexpr unsigned phaseBits = 3, pressBits = 29;
    static constexpr std::uint64_t pressMask = (std::uint64_t {1} << pressBits) - 1;
    static std::uint64_t pack (std::uint64_t generation, unsigned press, Phase phase) noexcept
    { return (generation << 32) | (std::uint64_t {press} << phaseBits) | static_cast<unsigned> (phase); }
    static Phase phaseOf (std::uint64_t now) noexcept { return static_cast<Phase> (now & ((1u << phaseBits) - 1)); }
    static unsigned pressOf (std::uint64_t now) noexcept { return static_cast<unsigned> ((now >> phaseBits) & pressMask); }
    static bool of (std::uint64_t now, std::uint64_t generation) noexcept
    { return generation != 0 && phaseOf (now) != Phase::none && (now >> 32) == (generation & 0xffffffffu); }
    static unsigned nextPress (std::uint64_t now) noexcept
    { const auto next = static_cast<unsigned> ((pressOf (now) + 1u) & pressMask); return next ? next : 1u; }
    bool move (std::uint64_t& now, Phase to) noexcept
    {
        const auto next = (now & ~std::uint64_t {(1u << phaseBits) - 1}) | static_cast<unsigned> (to);
        return word.compare_exchange_weak (now, next, std::memory_order_acq_rel, std::memory_order_acquire);
    }
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t> word {0};
};
}
