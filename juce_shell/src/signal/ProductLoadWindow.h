#pragma once
#include "ProductSignalApi.h"
#include "../live_compare/LiveCompareChainTiming.h"
#include <atomic>

namespace hypha::signal_product
{
// A side observation, never a render permit. Stored in POST, immutable
// once published. 100 is a bounded comparison slice, NOT an acceptance
// threshold, a promise of validity or a host qualification.
struct CallbackLoad
{
    std::int64_t expected {}, preRender {}, postRender {}, preProject {}, postProject {};
    Word preThread {}, postThread {}, preNs {}, postNs {};
    std::uint32_t rate {}, frames {};
};
struct LoadSummary
{
    double medianMs {}, p99Ms {}, medianPercent {}, p99Percent {};
    Word observed {};
};
static_assert (sizeof (CallbackLoad) == 80 && sizeof (LoadSummary) == 40);
extern "C" bool kirin_hypha_product_load_window (const KirinSignalTrialOwner*, const CallbackLoad*,
    std::uint32_t, std::uint32_t, std::uint8_t, LoadSummary*, std::uint32_t) noexcept;
class ProductLoadWindow final
{
    static constexpr unsigned capacity = 100;
    enum : unsigned { empty, pending, writing, stamped };
    struct End
    {
        std::atomic<unsigned> state {};
        std::atomic<Word> stamp {};
        Word started {}, writer {};
    };
    std::array<CallbackLoad, capacity> blocks {};
    std::array<End, capacity> finishes {};
    std::atomic<unsigned> opened {}, closed {};
    std::atomic<bool> broken {};
    static_assert (std::atomic<unsigned>::is_always_lock_free && std::atomic<Word>::is_always_lock_free);
public:
    // PRE's host receipt defines the expected slice before the end stamp
    // is available. A missing finish or POST cannot shift the slice.
    void expect (const NativeBlockFacts& f) noexcept
    {
        const auto n = opened.load (std::memory_order_relaxed);
        if (n == capacity || broken.load()) return;
        if (! f.tick || f.offline || ! f.positionValid || ! f.source || n != closed.load (std::memory_order_acquire))
        { broken.store (true); return; }
        auto& b = blocks[n];
        b.expected = f.render;
        b.rate = f.rate; b.frames = f.frames;
        auto& edge = finishes[n];
        edge.started = f.tick;
        edge.writer = live_compare::callbackThread();
        edge.state.store (pending, std::memory_order_release);
        opened.store (n + 1, std::memory_order_release);
    }
    // The audio path is one-write only, no locks, allocations, PCM, I/O
    // or statistics. The stamp is taken after PRE's own final work.
    void finish (const NativeBlockFacts& f) noexcept
    {
        const auto n = opened.load (std::memory_order_acquire);
        if (! n || broken.load()) return;
        auto& edge = finishes[n - 1];
        if (edge.started != f.tick) return;
        unsigned expected = pending;
        if (! edge.state.compare_exchange_strong (expected, writing)) return;
        auto& b = blocks[n - 1];
        b.preRender = f.render; b.preProject = f.position;
        b.preThread = live_compare::callbackThread();
        if (! b.preThread || b.preThread != edge.writer || f.frames != b.frames || f.rate != b.rate)
        { broken.store (true); return; }
        edge.stamp.store (live_compare::callbackWallNanos(), std::memory_order_release);
        edge.state.store (stamped, std::memory_order_release);
    }
    // f.tick is the first clock reading at POST callback entry, not
    // elapsed time measured while copying, verifying or clearing audio.
    void post (const NativeBlockFacts& f) noexcept
    {
        const auto n = closed.load (std::memory_order_relaxed);
        if (n == capacity || ! opened.load (std::memory_order_acquire) || broken.load()) return;
        if (n == opened.load (std::memory_order_acquire)) return;
        if (n + 1 != opened.load (std::memory_order_acquire)
            || finishes[n].state.load (std::memory_order_acquire) != stamped)
        { broken.store (true); return; }
        auto& b = blocks[n];
        if (! f.tick || f.offline || ! f.positionValid || f.frames != b.frames || f.rate != b.rate)
        { broken.store (true); return; }
        b.postThread = live_compare::callbackThread();
        b.postNs = f.tick;
        b.preNs = finishes[n].stamp.load (std::memory_order_acquire);
        b.postRender = f.render; b.postProject = f.position;
        closed.store (n + 1, std::memory_order_release);
    }
    // Non-RT only, after reclamation and the independent quiet witness.
    bool summarize (const KirinSignalTrialOwner* owner, LoadSummary& result) const noexcept
    {
        const auto count = closed.load (std::memory_order_acquire);
        if (broken.load() || ! count || count != opened.load (std::memory_order_acquire)) return false;
        // No current host observer certifies non-anticipative scheduling.
        // In particular !isNonRealtime() alone is not that certificate.
        constexpr std::uint8_t schedulingUnknown = 0;
        return kirin_hypha_product_load_window (owner, blocks.data(), sizeof (CallbackLoad), count, schedulingUnknown,
                                                &result, sizeof (result));
    }
};
}
