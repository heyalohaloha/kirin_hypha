#pragma once
#include "Clock.h"
#include "../HyphaSignalNativeReceipts.h"
#include "../local_blind/RtPublicationSlot.h"
#include "kirin_hypha_measure_signal_ffi.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

#if defined (_WIN32)
 #ifdef U07Q_PROVIDER
  #define U07Q_API __declspec(dllexport)
 #elif defined(U07Q_RUNTIME_BRIDGE)
  #define U07Q_API
 #else
  #define U07Q_API __declspec(dllimport)
 #endif
#else
 #define U07Q_API __attribute__((visibility("default")))
#endif

namespace hypha::u07q
{
namespace receipts = signal_measure::native_receipts;
struct Session;
// Only in the qualification bridge. Keep the old u8 verdict ABI unchanged.
struct TapAudit
{
    Word state = 0, frame = 0, channel = 0, zeroSignChanges = 0;
};
static_assert (sizeof (TapAudit) == 4 * sizeof (Word));
struct TinyTapAudit
{
    TapAudit taps;
    Word tinyFlushCount = 0, tinyFlushFirstFrame = 0, tinyFlushFirstChannel = 0;
};
static_assert (sizeof (TinyTapAudit) == 7 * sizeof (Word));
extern "C" {
Session* kirin_u07q_create (const std::uint8_t*, std::size_t, Word, Word, Word, Word, Word);
KirinSignalTrialOwner* kirin_u07q_prepare (Session*, Word);
std::uint8_t kirin_u07q_poll (Session*, const float**, std::size_t*, std::int64_t*);
std::uint8_t kirin_u07q_conclude (Session*, KirinSignalTrialOwner*, const float*, const float*,
                                 std::size_t, std::int64_t, std::int64_t);
std::uint8_t kirin_u07q_conclude_with_audit (Session*, KirinSignalTrialOwner*, const float*, const float*,
                                            std::size_t, std::int64_t, std::int64_t, TapAudit*);
std::uint8_t kirin_u07q_conclude_with_tiny_audit (Session*, KirinSignalTrialOwner*, const float*, const float*,
                                                 std::size_t, std::int64_t, std::int64_t, TinyTapAudit*);
std::uint8_t kirin_u07q_pre_stop_ack (const KirinSignalTrialOwner*);
void kirin_u07q_destroy (Session*);
}

// Every opaque Rust object stays in one loaded image, including destruction.
// The static products' separate Rust heaps never consume these pointers.
struct Api
{
    decltype (&kirin_u07q_create) create;
    decltype (&kirin_u07q_prepare) prepare;
    decltype (&kirin_u07q_poll) poll;
    decltype (&kirin_u07q_conclude) conclude;
    decltype (&kirin_u07q_destroy) destroy;
    decltype (&kirin_hypha_signal_post_rt_block) post_rt_block;
    decltype (&kirin_hypha_signal_post_rt_block_f64) post_rt_block_f64;
    decltype (&kirin_hypha_signal_post_rt_invalidate) post_rt_invalidate;
    decltype (&kirin_hypha_signal_pre_rt_block) pre_rt_block;
    decltype (&kirin_hypha_signal_pre_rt_block_f64) pre_rt_block_f64;
    decltype (&kirin_hypha_signal_pre_rt_invalidate) pre_rt_invalidate;
    decltype (&kirin_hypha_signal_trial_post) trial_post;
    decltype (&kirin_hypha_signal_trial_pre) trial_pre;
    decltype (&kirin_hypha_signal_trial_ready) trial_ready;
    decltype (&kirin_hypha_signal_trial_reclaimed) trial_reclaimed;
    decltype (&kirin_hypha_signal_trial_release_tail) trial_release_tail;
    decltype (&kirin_hypha_signal_trial_service) trial_service;
    decltype (&kirin_hypha_signal_trial_start) trial_start;
    decltype (&kirin_hypha_signal_trial_stop) trial_stop;
};
#if !defined(U07Q_RUNTIME_BRIDGE)
extern U07Q_API const Api api;
// A separate symbol prevents a new client from indexing past an old API table.
extern U07Q_API decltype (&kirin_u07q_conclude_with_audit) const concludeWithAudit;
extern U07Q_API decltype (&kirin_u07q_conclude_with_tiny_audit) const concludeWithTinyAudit;
extern U07Q_API decltype (&kirin_u07q_pre_stop_ack) const interruptedPreStopAck;
#endif

enum Side : unsigned { pre, post, tapA, tapB, count };

// One writer per tap. The control thread may only read the published prefix.
struct Tap
{
    std::vector<float> pcm;
    std::atomic<Word> committed { 0 };
    std::int64_t first = 0;
    std::int64_t quietEnd = -1;
    std::atomic<Word> quietFrames { 0 }, quietTick { 0 };
    template<class Buffer>
    void baseline (const Buffer& audio, Format f, std::int64_t position, Word tick) noexcept
    {
        bool quiet = true;
        for (int i = 0; i < audio.getNumSamples(); ++i)
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            {
                const auto value = audio.getSample (ch, i);
                quiet &= std::isfinite (value) && std::abs (value) < 1.0e-7;
            }
        const auto prior = position == quietEnd ? quietFrames.load() : 0;
        quietEnd = position + f.frames;
        quietFrames.store (quiet ? prior + f.frames : 0);
        quietTick.store (tick);
    }
    bool witnessed (Word now, Word rate) const noexcept
    {
        const auto tick = quietTick.load();
        return tick && tick <= now && now - tick <= 500000000 && quietFrames.load() * 2 >= rate;
    }

    template<class Buffer>
    bool append (const Buffer& audio, const Format& f, std::int64_t position, bool downstream) noexcept
    {
        auto offset = committed.load (std::memory_order_relaxed);
        if (offset == 0) first = position;
        if (position != first + static_cast<std::int64_t> (offset / f.channels)
            || offset + f.frames * f.channels > pcm.size()) return false;
        bool clean = true;
        for (int i = 0; i < audio.getNumSamples(); ++i)
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            {
                const auto sample = audio.getSample (ch, i);
                pcm[offset++] = static_cast<float> (sample);
                clean &= std::isfinite (sample) && (! downstream || std::abs (sample) < 1.0e-7);
            }
        committed.store (offset, std::memory_order_release);
        return clean;
    }
};

// These observations are diagnostic only. The admission clock below never
// consults them. A missing predecessor is distinct from a zero-length gap.
enum class FailureKind : unsigned
{
    general, host, position, epoch, format, channels, role, nativeClock, overlap,
    invalidWorker, timestamp, wrapper, timeline, playing, auxiliary, order, project,
    notIncreasing, adjacentGap, roleGap, release, seal, worker, overflow, ticket,
    tap, preparation, publication
};

struct Previous
{
    Side expected = count;
    Word last = 0, sameRole = 0;
    int sameWorker = -1;
};

struct Failure
{
    FailureKind kind = FailureKind::general;
    Side actual = count;
    Previous before;
    Format observed;
    int bufferChannels = -1;
    Word pinnedRevision = 0, seenRevision = 0;
};

// Read-only mirror for failures *before* the cycle's writing guard. Never
// read another callback's unprotected counters and never acquire that guard
// for diagnostics. A concurrent update means unknown, not a guessed role.
struct PriorCycle
{
    std::atomic<Word> sequence { 0 }, worker { 0 }, last { 0 }, byRole[count] {};
    std::atomic<Side> next { pre };
    void put (Side side, Side expected, Word tick, Word id) noexcept
    {
        const auto n = sequence.load();
        sequence.store (n + 1);
        last.store (tick);
        byRole[side].store (tick);
        next.store (expected);
        worker.store (id);
        sequence.store (n + 2);
    }
    Previous get (Side side, Word id) const noexcept
    {
        const auto n = sequence.load();
        if (n & 1) return {};
        const auto prior = worker.load();
        const Previous value { next.load(), last.load(), byRole[side].load(),
                               ! prior || ! id ? -1 : int (prior == id) };
        return n == sequence.load() ? value : Previous {};
    }
};

// Qualification only. A serial four-role cycle has no host sample origin.
// Positions are provisional until the following PRE closes the full quartet.
// Binding and base are fixed before publication; never reuse a previous ticket.
struct RelativeCycle
{
    Word ticket = 0, base = 0;
    std::atomic<bool> armed { false }, qualified { false };
    std::atomic<Word> closed { 0 }, sealed { 0 };
    std::atomic<Word> aEnd { 0 }, bEnd { 0 }; // published only after successful append
    std::atomic<std::int64_t> project { 0 };
    std::atomic_flag writing = ATOMIC_FLAG_INIT;
    Word since = 0, last = 0, worker = 0, first = 0;
    Word lastByRole[count] {}; // fixed ticket, same serialized writer as last
    Side next = pre;
    struct Stamp
    {
        std::atomic<Word> tick { 0 }, frame { 0 };
        void put (Word time, Word offset) noexcept
        {
            tick.store (0);
            frame.store (offset);
            tick.store (time);
        }
        bool take (Word time, std::int64_t& out) noexcept
        {
            if (! time || tick.load() != time) return false;
            const auto index = frame.load();
            if (! tick.compare_exchange_strong (time, 0)) return false;
            out = static_cast<std::int64_t> (index);
            return true;
        }
    } stamps[2]; // PRE and POST only

    PriorCycle prior;
    enum class Step { waiting, valid, invalid, complete };
    Step advance (Side side, const HostProcessClock& clock, Format f, Word tick,
                  std::int64_t& position, Word released, Word mutedEnd,
                  Failure* diagnostic = nullptr) noexcept
    {
        const auto reject = [diagnostic] (FailureKind kind) noexcept {
            if (diagnostic) diagnostic->kind = kind;
            return Step::invalid;
        };
        if (writing.test_and_set())
        {
            if (diagnostic) diagnostic->before = prior.get (side, callbackWorker());
            return reject (FailureKind::overlap);
        }
        struct Exit { std::atomic_flag& flag; ~Exit() { flag.clear(); } } release { writing };
        if (sealed.load()) return Step::complete;
        const auto id = callbackWorker();
        const auto& aux = clock.auxiliary;
        if (diagnostic)
            diagnostic->before = { next, last, lastByRole[side], ! id || ! worker ? -1 : int (worker == id) };
        if (! id) return reject (FailureKind::invalidWorker);
        if (! tick || clock.callbackNanos != tick) return reject (FailureKind::timestamp);
        if (f.wrapper != 2) return reject (FailureKind::wrapper);
        if (! clock.hasPosition || clock.clockSource != KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE)
            return reject (FailureKind::timeline);
        if (clock.playing) return reject (FailureKind::playing);
        if (aux.valid || (aux.source != AuxiliaryClockSource::unavailable
                       && aux.source != AuxiliaryClockSource::vst3Continuous))
            return reject (FailureKind::auxiliary);
        if (! armed.load()) return Step::waiting;
        if (! since)
        {
            if (side != pre) return Step::waiting; // publication may straddle a callback
            since = tick;
            first = base;
            if (base == 0) project.store (clock.positionSamples);
        }
        if (side != next) return reject (FailureKind::order);
        if (project.load() != clock.positionSamples) return reject (FailureKind::project);
        if (last && tick <= last) return reject (FailureKind::notIncreasing);
        if (last && tick - last >= 500000000) return reject (FailureKind::adjacentGap);
        // Global strict order above prevents underflow; retain the StopProbe
        // per-role freshness bound even if neighbouring roles are all fresh.
        if (lastByRole[side] && tick - lastByRole[side] >= 500000000)
            return reject (FailureKind::roleGap);
        if (side == pre)
        {
            if (last)
            {
                first += f.frames; // prior iteration reserved this increment
                // The PRE after the released POST closes its quartet. Do
                // not open or stamp another interval for this ticket.
                if (released)
                {
                    if (! qualified.load() || ! mutedEnd || first < mutedEnd || tick <= released
                        || aEnd.load() != first || bEnd.load() != first) return reject (FailureKind::release);
                    Word unset = 0;
                    if (! sealed.compare_exchange_strong (unset, first)) return reject (FailureKind::seal);
                    return Step::complete;
                }
                closed.store (first);
                if (tick - since >= 500000000 && first - base >= (Word (f.rate) + 1) / 2)
                    qualified.store (true);
            }
            worker = id;
        }
        if (worker != id) return reject (FailureKind::worker);
        if (first > Word (INT64_MAX) - f.frames) return reject (FailureKind::overflow);
        position = static_cast<std::int64_t> (first);
        if (side == pre || side == post) stamps[side].put (tick, first);
        next = side == pre ? tapA : side == tapA ? post : side == post ? tapB : pre;
        lastByRole[side] = tick;
        last = tick;
        prior.put (side, next, tick, id);
        return Step::valid;
    }
};

#include "InterruptedTail.h"

struct Run
{
    RelativeCycle relative;
    InterruptedTail interruptedTail;
    receipts::Binding binding {};
    std::shared_ptr<receipts::Exchange> exchange;
    std::shared_ptr<KirinSignalTrialOwner> owner;
    Format expected[count] {};
    std::uint32_t buffer = 0;
    PairedClock clock;
    // Each serial callback writes only its own slot.
    bool havePosition[count] {};
    std::int64_t stoppedPosition[count] {};
    Tap a, b;
    std::atomic<bool> capture { false }, failed { false };
    std::atomic<Word> releasedAt { 0 };
    std::atomic<Word> lastWrite { 0 }, lastMute { 0 }, muteEnd { 0 };
    std::atomic<Word> reason { 0 }, interruptedAt { 0 }, firstBlockedPre { UINT64_MAX };
    bool ready = false, finished = false; // control only
    // Only the original reason-CAS winner writes the fixed-size payload.
    // Racing aborts still invalidate the run immediately. Only the non-RT
    // evidence writer reads the record, after the matching release.
    Failure firstFailure;
    std::atomic<bool> failurePublished { false };
    void abort (Word why = 1, Word when = 0, const Failure& detail = {}) noexcept
    {
        if (why == 3)
        {
            interruptedTail.pairLost.store (true);
            interruptedTail.invalidate();
        }
        Word empty = 0;
        if (reason.compare_exchange_strong (empty, why))
        {
            interruptedAt.store (when);
            firstFailure = detail;
            failurePublished.store (true, std::memory_order_release);
        }
        failed.store (true);
    }
    bool needsInterruptedTail() const noexcept
    {
        if (! relative.ticket || ! failed.load()) return false;
        const auto why = reason.load();
        if (why == 11 || why == 12 || why == 13 || why == 14) return true;
        // Render restart and audio-device reprepare can revoke a live run
        // before a role reports the specific host or geometry fault. A failed
        // prepare which never started must not gain a release path.
        if (why == 1 && capture.load()) return true;
        if (why == 8 && capture.load() && failurePublished.load (std::memory_order_acquire)
            && (firstFailure.kind == FailureKind::preparation || firstFailure.kind == FailureKind::epoch
                || firstFailure.kind == FailureKind::format)) return true;
        // A host bypass can skip POST entirely. Recognize the exact missing-
        // POST shape without labelling all order faults as bypass.
        return why == 8 && failurePublished.load (std::memory_order_acquire)
            && firstFailure.kind == FailureKind::order
            && firstFailure.before.expected == post && firstFailure.actual == tapB;
    }
    void preparationChanged (unsigned role, Word pinned, Word observed, Word when) noexcept
    {
        Failure detail;
        detail.kind = FailureKind::preparation;
        detail.actual = static_cast<Side> (role);
        detail.pinnedRevision = pinned;
        detail.seenRevision = observed;
        abort (8, when, detail);
    }
    void callbackFailed (Word why, Word when, Side side, Format actual, int channels,
                         FailureKind kind, const Previous* before = nullptr) noexcept
    {
        Failure detail;
        detail.kind = kind;
        detail.actual = side;
        detail.observed = actual;
        detail.bufferChannels = channels;
        if (before) detail.before = *before;
        else if (relative.ticket) detail.before = relative.prior.get (side, callbackWorker());
        abort (why, when, detail);
    }
};

struct Participant
{
    // Accessed by the local callback only through a pinned RT publication.
    Passive passive;
    std::atomic<Word> positive { 0 }, invalidations { 0 };
    Word incarnation = 0; // assigned once under the registry lock
    local_blind::RtPublicationSlot<std::shared_ptr<Run>> current;
    // Shared control fields are protected by Registry::lock. No JUCE object
    // or processor pointer is visible across PRE and POST modules.
    std::atomic<Side> side { pre };
    static_assert (std::atomic<Side>::is_always_lock_free);
    std::string id, os, arch, executable, version;
    std::atomic<bool>* publish = nullptr;
    std::shared_ptr<Run> assigned;
    bool idle = false;
    void revoke() noexcept
    {
        current.withRealtime ([] (auto& run) {
            run->interruptedTail.invalidate(); // never reuse a quiet interval across a native lifecycle edge
            run->abort();
        });
        invalidations.fetch_add (1);
        positive.store (0);
    }
};

struct Registry
{
    std::mutex lock;
    std::vector<Participant*> participants;
    Word serial = 0;
};
#if !defined(U07Q_RUNTIME_BRIDGE)
U07Q_API Registry& registry();
U07Q_API std::shared_ptr<Run> makeRun (Session*, const receipts::Binding&, std::uint32_t process);
#endif

#if defined(_WIN32)
inline constexpr std::uint32_t bridgeAbiV1 = 1;
struct BridgeExportsV1
{
    std::uint32_t abi, size;
    Api calls;
    decltype (&kirin_u07q_conclude_with_audit) audit;
    decltype (&kirin_u07q_conclude_with_tiny_audit) tinyAudit;
    decltype (&kirin_u07q_pre_stop_ack) stopAck;
    Registry& (*registry)();
    std::shared_ptr<Run> (*makeRun)(Session*, const receipts::Binding&, std::uint32_t);
};
#endif

#if defined(U07Q_RUNTIME_BRIDGE)
bool ensureBridge() noexcept; // control thread only
bool bridgeReady() noexcept;  // atomic read only, never invokes the loader
const Api& bridgeApi() noexcept;
void destroyBridgeSession(Session*) noexcept;
Registry& registry();
std::shared_ptr<Run> makeRun(Session*, const receipts::Binding&, std::uint32_t);
std::uint8_t interruptedPreStopAck(const KirinSignalTrialOwner*);
std::uint8_t concludeWithTinyAudit(Session*, KirinSignalTrialOwner*, const float*, const float*,
                                  std::size_t, std::int64_t, std::int64_t, TinyTapAudit*);
#else
inline bool ensureBridge() noexcept { return true; }
inline bool bridgeReady() noexcept { return true; }
inline const Api& bridgeApi() noexcept { return api; }
inline void destroyBridgeSession(Session* session) noexcept { api.destroy(session); }
#endif
}
