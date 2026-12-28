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
// Matches the qualification-feature-only Rust repr(C) record.
struct QualificationEvidence
{
    std::uint32_t valid {}, channels {}, rate {}, syncFrames {};
    std::uint64_t programFrames {};
    std::int64_t aReferenceFrame {};
    std::uint64_t mOffsetFrames {}, inputFrames {};
    double lag[2] {}, normalizedPeak[2] {}, bMax {};
    std::uint8_t programDigest[32] {};
};
static_assert (sizeof (QualificationEvidence) == 120);
extern "C" {
Session* kirin_u07q_create (const std::uint8_t*, std::size_t, Word, Word, Word, Word, Word);
KirinSignalTrialOwner* kirin_u07q_prepare (Session*, Word);
std::uint8_t kirin_u07q_poll (Session*, const float**, std::size_t*, std::int64_t*);
std::uint8_t kirin_u07q_conclude (Session*, KirinSignalTrialOwner*, const float*, const float*,
                                 std::size_t, std::int64_t, std::int64_t);
std::uint8_t kirin_u07q_qualification_evidence (const Session*, QualificationEvidence*);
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
    decltype (&kirin_u07q_qualification_evidence) qualificationEvidence;
    decltype (&kirin_hypha_signal_post_rt_block) post_rt_block;
    decltype (&kirin_hypha_signal_post_rt_block_f64) post_rt_block_f64;
    decltype (&kirin_hypha_signal_post_rt_invalidate) post_rt_invalidate;
    decltype (&kirin_hypha_signal_post_rt_released) post_rt_released;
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
    decltype (&kirin_hypha_signal_post_rt_release_only) post_rt_release_only;
    decltype (&kirin_hypha_signal_post_rt_end) post_rt_end;
    decltype (&kirin_hypha_signal_trial_may_release) trial_may_release;
};
extern U07Q_API const Api api;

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

struct Run
{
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
    // Independent positive observations for this pinned diagnostic run, not a cause or timestamp.
    enum ObservedHostFlag : Word { observedRecord = 1, observedOffline = 2, observedBypass = 4 };
    static_assert (std::atomic<Word>::is_always_lock_free);
    std::atomic<Word> observedHostFlags { 0 };
    void noteHostFlags (Word flags) noexcept
    {
        observedHostFlags.fetch_or (flags, std::memory_order_relaxed);
    }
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
    std::atomic<Word> positive { 0 };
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
