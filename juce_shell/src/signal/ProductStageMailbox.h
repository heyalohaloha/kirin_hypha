#pragma once
#include <atomic>
#include <cstdint>
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
 #include <chrono>
 #include <condition_variable>
 #include <mutex>
 #include <thread>
#endif
#include <memory>
#include <utility>

namespace hypha::signal_product
{
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
inline std::atomic<unsigned> stageDelayForTestMs {};
inline std::atomic<bool> stageDelayEnteredForTest {}, stageDelayFinishedForTest {}, stageDelayJoinedForTest {};
// A stage held whatever the cancel mark says, a stage that throws, and a reader kept
// inside its short locked section: the three states a timing alone cannot reach.
inline std::atomic<bool> stageHoldForTest {}, stageThrowForTest {},
                         readerHoldEnteredForTest {};
inline std::atomic<unsigned> readerHoldForTestMs {};
// The reader of a held stage says that it is gone, so that a test waits for that and not for a guessed time.
struct HeldReaderForTest
{
    void watch() { const std::lock_guard<std::mutex> own (lock); gone = false; }
    void leaves() { { const std::lock_guard<std::mutex> own (lock); gone = true; } told.notify_all(); }
    bool left (std::chrono::milliseconds longest)
    { std::unique_lock<std::mutex> own (lock); return told.wait_for (own, longest, [this] { return gone; }); }
private:
    std::mutex lock;
    std::condition_variable told;
    bool gone = false;
};
inline HeldReaderForTest stageHeldReaderForTest;
// The reader takes a ready result back between the registry's check and its peek.
inline std::atomic<bool> stageReclaimAfterReadyForTest {}, stageReclaimForTest {}, stageReclaimedForTest {};
// Longest a registry call kept its caller (the DAW's screen thread), in microseconds.
inline std::atomic<unsigned> registryLongestForTestUs {};
// Where the long stage ran: which thread, and whether that thread was in a registry call.
inline thread_local bool inRegistryCallForTest {};
inline std::atomic<std::size_t> stageThreadForTest {};
inline std::atomic<bool> stageUnderRegistryForTest {};
#endif
struct StageWork
{
    std::uint64_t run {}, take {}, generation {}, epoch {};
    std::uint64_t nextRun {}, nextTake {};
    std::uint32_t slot {};
    bool sameReceipt (const StageWork& other) const noexcept
    {
        return run == other.run && take == other.take && generation == other.generation
            && epoch == other.epoch && nextRun == other.nextRun && nextTake == other.nextTake
            && slot == other.slot;
    }
};
// One registry producer/consumer and the existing receiptReader.  No RT
// caller reads or writes Work, Result, or their dynamically-owned storage.
// Registry serializes request()/take()/discard(); worker owns calculation and
// destruction of rejected payloads.  No join, wait, or destructor in take().
template <class Result>
class StageMailbox final
{
public:
    enum class Phase : unsigned { idle, requested, working, ready, taken, discard };
    Phase phase() const noexcept { return state.load (std::memory_order_acquire); }
    bool active() const noexcept { return phase() != Phase::idle; }
    bool ready() const noexcept { return phase() == Phase::ready; }
    bool reserved (std::uint32_t index) const noexcept { return active() && work.slot == index; }
    bool request (StageWork value) noexcept
    {
        if (active() || !value.run || !value.take || !value.generation || !value.epoch
            || !value.nextRun || !value.nextTake) return false;
        work = value;
        cancelled.store (false, std::memory_order_relaxed);
        state.store (Phase::requested, std::memory_order_release);
        return true;
    }
    // May be called by a controlling thread, even while calculation runs.
    void cancel() noexcept { cancelled.store (true, std::memory_order_release); }
    bool isCancelled() const noexcept { return cancelled.load (std::memory_order_acquire); }
    const StageWork* peek() const noexcept { return ready() ? &work : nullptr; }
    // A result of nullptr is also a completed observation; distinguish from
    // absence of the terminal event via the boolean return.
    bool take (const StageWork& expected, std::unique_ptr<Result>& out) noexcept
    {
        if (!ready() || !work.sameReceipt (expected) || isCancelled() || out)
            return false;
        auto phase = Phase::ready;
        if (!state.compare_exchange_strong (phase, Phase::taken, std::memory_order_acq_rel)) return false;
        out = std::move (result);
        return true;
    }
    // Registry returns the consumed container (normally empty) for reader-side destruction.
    bool finishTaken (std::unique_ptr<Result> out) noexcept
    {
        if (phase() != Phase::taken) return false;
        result = std::move(out);
        state.store (Phase::discard, std::memory_order_release);
        return true;
    }
    // No rejected object is destroyed on this registry call.
    bool discardReady() noexcept
    {
        auto phase = Phase::ready;
        return state.compare_exchange_strong (phase, Phase::discard, std::memory_order_acq_rel);
    }
    template<class Maintain>
    bool maintainReady (Maintain&& maintain) noexcept
    {
        auto phase = Phase::ready;
        if (!state.compare_exchange_strong (phase, Phase::working, std::memory_order_acq_rel)) return false;
        std::forward<Maintain>(maintain)(result.get());
        state.store (Phase::ready, std::memory_order_release);
        return true;
    }
    template<class Calculate>
    bool service (Calculate&& calculate) noexcept
    {
        auto p = phase();
        if (p == Phase::discard)
        {
            result.reset(); // only the existing worker runs this potentially slow destructor
            state.store (Phase::idle, std::memory_order_release);
            return true;
        }
        if (p != Phase::requested) return false;
        state.store (Phase::working, std::memory_order_release);
        try { if (!isCancelled()) result = std::forward<Calculate> (calculate) (work); }
        catch (...) { result.reset(); }
        if (isCancelled()) result.reset();
        state.store (Phase::ready, std::memory_order_release);
        return true;
    }
private:
    std::atomic<Phase> state { Phase::idle };
    std::atomic<bool> cancelled {};
    StageWork work {};
    std::unique_ptr<Result> result;
};
}
