#pragma once
#include "ProductSignalApi.h"
#include "ProductLoadProof.h"
#include "AutoCpuWindowCount.h"
#include "../live_compare/LiveCompareChainTiming.h"
#include <atomic>

namespace hypha::signal_product
{
// A side observation, never a render permit. Stored in POST, immutable
// once published. Observe a fixed prefix; never slide around missing events.
// This yields no host permission and never drives the sound path.
struct CallbackLoad
{
    std::int64_t expected {}, preRender {}, postRender {}, preProject {}, postProject {};
    Word preThread {}, postThread {}, preStarted {}, preNs {}, postNs {};
    std::uint32_t rate {}, frames {};
};
struct LoadSummary
{
    double medianMs {}, p99Ms {}, medianPercent {}, p99Percent {};
    Word observed {}, reason {};
};
static_assert (sizeof (CallbackLoad) == 88 && sizeof (LoadSummary) == 48);
extern "C" bool kirin_hypha_product_load_window (KirinSignalTrialOwner*, const CallbackLoad*,
    std::uint32_t, std::uint32_t, std::uint8_t, LoadSummary*, std::uint32_t) noexcept;
class ProductLoadWindow final
{
    static constexpr unsigned capacity = autoCpuMaxBlocks;
    enum : unsigned { offline = 1, threadChanged = 2, insufficient = 4, invalid = 5 };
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
    std::atomic<unsigned> broken {};
    void fail (unsigned reason) noexcept
    {
        unsigned ok = 0;
        broken.compare_exchange_strong (ok, reason, std::memory_order_release, std::memory_order_relaxed);
    }
    static_assert (std::atomic<unsigned>::is_always_lock_free && std::atomic<Word>::is_always_lock_free);
public:
    // PRE's host receipt defines the expected slice before the end stamp
    // is available. A missing finish or POST cannot shift the slice.
    void expect (const NativeBlockFacts& f) noexcept
    {
        const auto n = opened.load (std::memory_order_relaxed);
        if (n == capacity || broken.load()) return;
        if (f.offline) { fail (offline); return; }
        if (! f.tick || ! f.positionValid || ! f.source || n != closed.load (std::memory_order_acquire))
        { fail (invalid); return; }
        auto& b = blocks[n];
        b.expected = f.render; b.preStarted = f.tick;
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
        if (! b.preThread || b.preThread != edge.writer) { fail (threadChanged); return; }
        if (f.offline) { fail (offline); return; }
        if (f.frames != b.frames || f.rate != b.rate)
        { fail (invalid); return; }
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
        { fail (invalid); return; }
        auto& b = blocks[n];
        if (f.offline) { fail (offline); return; }
        if (! f.tick || ! f.positionValid || f.frames != b.frames || f.rate != b.rate)
        { fail (invalid); return; }
        b.postThread = live_compare::callbackThread();
        b.postNs = f.tick;
        b.preNs = finishes[n].stamp.load (std::memory_order_acquire);
        b.postRender = f.render; b.postProject = f.position;
        closed.store (n + 1, std::memory_order_release);
    }
    // Read an existing per-take post-render PRE write marker; no new callback state.
    bool hasCurrentPreWrite() const noexcept
    {
        return opened.load (std::memory_order_acquire) != 0
            && finishes[0].state.load (std::memory_order_acquire) == stamped;
    }
    // Non-RT only, after reclamation and the independent quiet witness.
    bool summarize (KirinSignalTrialOwner* owner, LoadSummary& result) const noexcept
    {
        const auto count = closed.load (std::memory_order_acquire);
        const auto failure = broken.load (std::memory_order_acquire);
        const auto reason = failure ? failure : (count != opened.load (std::memory_order_acquire) ? invalid
                                             : (count < autoCpuMinBlocks + autoCpuWarmupBlocks ? insufficient : 0u));
        // No caller-supplied success flag: Rust independently checks all
        // clocks against the complete sealed span before returning a statistic.
        return kirin_hypha_product_load_window (owner, blocks.data(), sizeof (CallbackLoad), count,
                                                static_cast<std::uint8_t> (reason),
                                                &result, sizeof (result));
    }
};
}
