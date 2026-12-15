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
extern "C" {
Session* kirin_u07q_create (const std::uint8_t*, std::size_t, Word, Word, Word, Word, Word);
KirinSignalTrialOwner* kirin_u07q_prepare (Session*, Word);
std::uint8_t kirin_u07q_poll (Session*, const float**, std::size_t*, std::int64_t*);
std::uint8_t kirin_u07q_conclude (Session*, KirinSignalTrialOwner*, const float*, const float*,
                                 std::size_t, std::int64_t, std::int64_t);
std::uint8_t kirin_u07q_conclude_with_audit (Session*, KirinSignalTrialOwner*, const float*, const float*,
                                            std::size_t, std::int64_t, std::int64_t, TapAudit*);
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
extern U07Q_API const Api api;
// A separate symbol prevents a new client from indexing past an old API table.
extern U07Q_API decltype (&kirin_u07q_conclude_with_audit) const concludeWithAudit;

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

    enum class Step { waiting, valid, invalid, complete };
    Step advance (Side side, const HostProcessClock& clock, Format f, Word tick,
                  std::int64_t& position, Word released, Word mutedEnd) noexcept
    {
        if (writing.test_and_set()) return Step::invalid;
        struct Exit { std::atomic_flag& flag; ~Exit() { flag.clear(); } } release { writing };
        if (sealed.load()) return Step::complete;
        const auto id = callbackWorker();
        const auto& aux = clock.auxiliary;
        if (! id || ! tick || clock.callbackNanos != tick || f.wrapper != 2
            || ! clock.hasPosition || clock.clockSource != KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE
            || clock.playing || aux.valid || (aux.source != AuxiliaryClockSource::unavailable
                && aux.source != AuxiliaryClockSource::vst3Continuous)) return Step::invalid;
        if (! armed.load()) return Step::waiting;
        if (! since)
        {
            if (side != pre) return Step::waiting; // publication may straddle a callback
            since = tick;
            first = base;
            if (base == 0) project.store (clock.positionSamples);
        }
        if (side != next || project.load() != clock.positionSamples
            || (last && (tick <= last || tick - last >= 500000000))) return Step::invalid;
        // Global strict order above prevents underflow; retain the StopProbe
        // per-role freshness bound even if neighbouring roles are all fresh.
        if (lastByRole[side] && tick - lastByRole[side] >= 500000000) return Step::invalid;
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
                        || aEnd.load() != first || bEnd.load() != first) return Step::invalid;
                    Word unset = 0;
                    if (! sealed.compare_exchange_strong (unset, first)) return Step::invalid;
                    return Step::complete;
                }
                closed.store (first);
                if (tick - since >= 500000000 && first - base >= (Word (f.rate) + 1) / 2)
                    qualified.store (true);
            }
            worker = id;
        }
        if (worker != id || first > Word (INT64_MAX) - f.frames) return Step::invalid;
        position = static_cast<std::int64_t> (first);
        if (side == pre || side == post) stamps[side].put (tick, first);
        next = side == pre ? tapA : side == tapA ? post : side == post ? tapB : pre;
        lastByRole[side] = tick;
        last = tick;
        return Step::valid;
    }
};

struct Run
{
    RelativeCycle relative;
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
    void abort (Word why = 1, Word when = 0) noexcept
    {
        Word empty = 0;
        if (reason.compare_exchange_strong (empty, why)) interruptedAt.store (when);
        failed.store (true);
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
        current.withRealtime ([] (auto& run) { run->abort(); });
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
U07Q_API Registry& registry();
U07Q_API std::shared_ptr<Run> makeRun (Session*, const receipts::Binding&, std::uint32_t process);
}
