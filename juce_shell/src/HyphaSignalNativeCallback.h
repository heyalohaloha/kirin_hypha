#pragma once

#include "HostProcessClock.h"
#include "HostExecutableIdentity.h"
#include "HyphaSignalNativeReceipts.h"
#include "kirin_hypha_measure_signal_ffi.h"
#include "kirin_hypha_capture_clock.h"
#include "local_blind/RtPublicationSlot.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <memory>
#include <type_traits>

namespace hypha::signal_measure
{
struct NativeTrialLifetime final
{
    std::shared_ptr<KirinSignalTrialOwner> owner;
    std::atomic<bool> publishedTogether { false }, reclaimed { false }, detached { false };
    static_assert (std::atomic<bool>::is_always_lock_free);
};

// One actual paired render authority, owned off RT. An implementation
// makes a bounded read of the role's proven native clock; no locks or I/O.
class NativeRenderAuthority
{
public:
    struct Facts
    {
        std::uint64_t clockId = 0, epoch = 0;
        std::int64_t position = 0;
        std::uint8_t source = 0, recording = 0;
       #if defined (KIRIN_HYPHA_U07Q)
        std::uint64_t releasePrepareEpoch = 0; // old route key, never capture authority
       #endif
    };
    virtual ~NativeRenderAuthority() = default;
    virtual bool observe (bool post, const HostProcessClock&, Facts&) const noexcept = 0;
   #if defined (KIRIN_HYPHA_U07Q)
    virtual bool qualificationFence() const noexcept { return false; }
    virtual bool permitsQualificationPass (std::uint64_t) const noexcept { return false; }
   #endif
};

// Created by the non-RT safety controller, not by an editor view or this adapter.
struct NativeCommand final
{
    std::shared_ptr<NativeTrialLifetime> lifetime;
    std::shared_ptr<const NativeRenderAuthority> renderAuthority;
    host_identity::MeasureIdentity expectedHost;
    // Local owner pins a mapped receipt queue; the mapping does not hold this pointer.
    std::shared_ptr<native_receipts::Exchange> nativeReceipts;
    std::uint64_t receiptWriter = 0;
    native_receipts::Binding receiptBinding;
    native_receipts::Cursor peerReceipts; // sole non-RT control reader
    bool postSide = false;
    KirinSignalPreRt* pre = nullptr;
    KirinSignalPostRt* post = nullptr;
    std::uint64_t plan = 0, preparation = 0, exactPair = 0;
    std::uint32_t confirmedBufferFrames = 0;
    std::uint64_t captureOffset = 0; // serial callback only
    std::array<float, 8192> original {};
    std::atomic<bool> postFence { false };
    std::atomic<bool> finished { false };
    bool detachObserved = false; // serial callback only
    std::atomic<std::uint64_t> preReadoutRevision { 0 }, preReadoutStamp { 0 };
    std::atomic<float> preReadoutPeak { 0.f };
    static_assert (std::atomic<float>::is_always_lock_free && std::atomic<std::uint64_t>::is_always_lock_free);

    void publishPreReadout (std::uint64_t stamp, float peak = 0.f) noexcept
    {
        preReadoutRevision.fetch_add (1);
        preReadoutPeak.store (peak);
        preReadoutStamp.store (stamp);
        preReadoutRevision.fetch_add (1);
    }
    std::uint64_t uiGeneration = 0; // published before handing to the message thread
};

struct BlockOutcome
{
    bool isolated = false, postCleared = false;
    std::uint32_t preWrittenFrames = 0;
};

class NativeCallback
{
public:
    void invalidateForNativeRelease() noexcept
    {
        commands.withRealtime ([] (NativeCommand& command) {
            command.lifetime->detached.store (true, std::memory_order_seq_cst);
            if (auto* exchange = command.nativeReceipts.get())
                exchange->revoke (command.postSide ? native_receipts::Producer::post : native_receipts::Producer::pre,
                                  command.receiptWriter);
        });
    }
    bool canPrepare (NativeCommand& next, bool nativeAax) noexcept
    {
        commands.collect();
        if (commands.hasStorage() || ! next.lifetime || ! next.lifetime->owner || ! next.renderAuthority
            || next.plan == 0 || next.preparation == 0 || next.exactPair == 0
            || next.confirmedBufferFrames == 0 || next.lifetime->detached.load (std::memory_order_acquire)
            || next.lifetime->publishedTogether.load (std::memory_order_acquire))
            return false;
        // Non-RT host identity belongs to this running native module, not
        // the request or the other plug-in's executable description.
        if (! next.expectedHost.complete()) return false;
        const auto ownHost = host_identity::currentForMeasure (nativeAax);
        if (! ownHost.complete() || ownHost.osBuild != next.expectedHost.osBuild
            || ownHost.processArchitecture != next.expectedHost.processArchitecture
            || ownHost.name != next.expectedHost.name || ownHost.exactVersion != next.expectedHost.exactVersion)
            return false;
        // PRE and POST are separate native modules. A local Rust owner alone
        // cannot prove that the exact peer receives this trial's observations.
        if (! receiptRouteCurrent (next)
            || next.receiptBinding.plan != next.plan || next.receiptBinding.preparation != next.preparation
            || next.receiptBinding.pair != next.exactPair || next.receiptBinding.run == 0
            || next.receiptBinding.clock == 0 || next.receiptBinding.epoch == 0)
            return false;
        // A caller cannot attach a port from a different trial.
        next.pre = next.postSide ? nullptr : kirin_hypha_signal_trial_pre (next.lifetime->owner.get());
        next.post = next.postSide ? kirin_hypha_signal_trial_post (next.lifetime->owner.get()) : nullptr;
        return next.pre != nullptr || next.post != nullptr;
    }

    // Preparation publisher is off RT and supplies the actual processor wrapper.
    bool publishPrepared (std::unique_ptr<NativeCommand> next, bool nativeAax) noexcept
    {
        if (! next || ! canPrepare (*next, nativeAax) || publicationSequence == UINT64_MAX) return false;
        next->uiGeneration = ++publicationSequence;
        return commands.publish (std::move (next));
    }

    void discardUnpublished() noexcept
    {
        const auto* current = commands.control();
        if (current != nullptr && ! current->lifetime->publishedTogether.load (std::memory_order_acquire))
            commands.retire();
    }

    native_receipts::Cursor::Read nextPeerObservation (native_receipts::Receipt& out) noexcept
    {
        auto current = commands.borrowControl();
        if (current == nullptr || ! current->nativeReceipts
            || ! current->lifetime->publishedTogether.load (std::memory_order_acquire))
            return native_receipts::Cursor::Read::unavailable;
        const auto result = current->peerReceipts.next (*current->nativeReceipts,
            current->postSide ? native_receipts::Producer::post : native_receipts::Producer::pre,
            current->receiptWriter, out);
        if (result == native_receipts::Cursor::Read::discontinuity)
            current->lifetime->detached.store (true, std::memory_order_seq_cst);
        return result;
    }

    enum class UserAction { start, stop, releaseQuietTail };

    std::uint64_t currentUserGeneration() noexcept
    {
        auto trial = commands.borrowControl();
        return trial != nullptr && trial->postSide
            && trial->lifetime->publishedTogether.load (std::memory_order_acquire) ? trial->uiGeneration : 0;
    }

   #if defined (KIRIN_HYPHA_U07Q)
    bool ownsQualificationRelease (const KirinSignalTrialOwner*, std::uint64_t, std::uint64_t) noexcept;
    void acknowledgeInterruptedPre() noexcept;
   #endif

    bool controlReady() noexcept
    {
        auto trial = commands.borrowControl();
        return trial != nullptr && trial->postSide
            && trial->lifetime->publishedTogether.load (std::memory_order_acquire)
            && ! trial->lifetime->detached.load (std::memory_order_acquire)
            && receiptRouteCurrent (*trial.operator->())
            && kirin_hypha_signal_trial_ready (trial->lifetime->owner.get()) != 0;
    }

    // Called only on the POST message thread for an explicit UI action.
    // Changing the view, preparing the plug-in, or polling do not call this.
    bool userAction (UserAction action, std::uint64_t sequence) noexcept
    {
        auto trial = commands.borrowControl();
        if (trial == nullptr || ! trial->postSide
            || ! trial->lifetime->publishedTogether.load (std::memory_order_acquire))
            return false;
        auto* owner = trial->lifetime->owner.get();
        switch (action)
        {
            case UserAction::start: return ! trial->lifetime->detached.load (std::memory_order_acquire)
                                          && receiptRouteCurrent (*trial.operator->())
                                          && kirin_hypha_signal_trial_start (owner, sequence, 1500) != 0;
            case UserAction::stop:  kirin_hypha_signal_trial_stop (owner); return true;
            case UserAction::releaseQuietTail: return kirin_hypha_signal_trial_release_tail (owner) != 0;
        }
        return false;
    }

    struct PreReadout { std::uint64_t generation = 0; float peak = 0.f; };
    PreReadout preReadout (std::uint64_t now) noexcept
    {
        auto trial = commands.borrowControl();
        if (trial == nullptr || trial->postSide || ! receiptRouteCurrent (*trial.operator->())
            || ! trial->lifetime->publishedTogether.load() || trial->lifetime->detached.load()) return {};
        const auto revision = trial->preReadoutRevision.load();
        const auto stamp = trial->preReadoutStamp.load();
        const auto peak = trial->preReadoutPeak.load();
        if ((revision & 1) != 0 || revision != trial->preReadoutRevision.load()
            || stamp == 0 || now < stamp || now - stamp > 100000000 || trial->lifetime->detached.load()) return {};
        return { trial->uiGeneration, peak };
    }

    void stopFromPre (std::uint64_t generation) noexcept
    {
        auto trial = commands.borrowControl();
        if (generation == 0 || trial == nullptr || trial->postSide || trial->uiGeneration != generation
            || ! trial->lifetime->publishedTogether.load() || ! receiptRouteCurrent (*trial.operator->())) return;
        trial->lifetime->detached.store (true);
        trial->nativeReceipts->revoke (native_receipts::Producer::pre, trial->receiptWriter);
    }

    bool hasPrepared() const noexcept { return commands.hasPublishedRealtime(); }
    bool ownsPostOutput() const noexcept { return outputOwned.load (std::memory_order_acquire); }

    // An active POST command is never withdrawn just to stop its work.
    // The control owner must revoke PRE and let the real POST tail complete.
    bool retireCompleted() noexcept
    {
        const auto* current = commands.control();
        if (current == nullptr || ! current->finished.load (std::memory_order_acquire)
            || current->postFence.load (std::memory_order_acquire))
            return false;
        return commands.retire();
    }

    void collect() noexcept { commands.collect(); }

    // The POST message thread is the only Rust control owner. PRE only
    // observes the shared, same-trial reclaim and can then retire its slot.
    void serviceOwner() noexcept
    {
        auto current = commands.borrowControl();
        if (current == nullptr) return;
        auto& lifetime = *current->lifetime;
        if (! lifetime.publishedTogether.load (std::memory_order_acquire)) return;
        if (! receiptRouteCurrent (*current.operator->()))
            lifetime.detached.store (true, std::memory_order_seq_cst);
        if (current->postSide && ! lifetime.reclaimed.load (std::memory_order_acquire))
        {
            if (lifetime.detached.load (std::memory_order_acquire))
                kirin_hypha_signal_trial_stop (lifetime.owner.get());
            kirin_hypha_signal_trial_service (lifetime.owner.get());
            if (kirin_hypha_signal_trial_reclaimed (lifetime.owner.get()) != 0)
                lifetime.reclaimed.store (true, std::memory_order_release);
        }
        if (! lifetime.reclaimed.load (std::memory_order_acquire)
            || current->postFence.load (std::memory_order_acquire))
            return;
        current.reset();
        retireAfterReclaim();
    }

    // Only after a real Rust reclaim for this command, never on a UI stop request.
    bool retireAfterReclaim() noexcept
    {
        const auto* current = commands.control();
        if (current == nullptr || ! current->lifetime->reclaimed.load (std::memory_order_acquire)
            || current->postFence.load (std::memory_order_acquire))
            return false;
        return commands.retire();
    }

    template <typename Sample>
    bool withoutUsableNativePath (juce::AudioBuffer<Sample>& audio, bool post) noexcept
    {
        bool isolated = false;
        commands.withRealtime ([&] (NativeCommand& command) {
            if (! command.lifetime->publishedTogether.load (std::memory_order_acquire)) return;
            if (post && command.post != nullptr)
            {
                kirin_hypha_signal_post_rt_invalidate (command.post);
                if (command.postFence.load (std::memory_order_relaxed))
                {
                    audio.clear(); // Do not round tiny original doubles through float first.
                    isolated = true;
                }
            }
            else if (! post && command.pre != nullptr)
            {
                command.publishPreReadout (0);
                kirin_hypha_signal_pre_rt_invalidate (command.pre);
            }
        });
        return isolated;
    }

    template <typename NativeSample>
    BlockOutcome process (juce::AudioBuffer<NativeSample>& audio, const HostProcessClock& clock,
                  std::uint64_t callbackNanos, std::uint64_t prepareEpoch, std::uint32_t rate,
                  std::uint8_t wrapper, bool post, int channels,
                  std::uint8_t hostTransport, bool offline, bool bypassed,
                  bool outputReserved) noexcept
    {
        static_assert (std::is_same_v<NativeSample, float> || std::is_same_v<NativeSample, double>);
        constexpr std::uint8_t nativePrecision = std::is_same_v<NativeSample, double> ? 64 : 32;
        BlockOutcome outcome;
        commands.withRealtime ([&] (NativeCommand& command) {
            if (! post) command.publishPreReadout (0);
            const auto frames = audio.getNumSamples();
            const auto oldFence = command.postFence.load (std::memory_order_relaxed);
            const auto preserveFence = [&] {
                if (! post || ! oldFence) return;
                audio.clear();
                outcome.isolated = outcome.postCleared = true;
            };
            if (! command.lifetime->publishedTogether.load (std::memory_order_acquire)
                || command.finished.load (std::memory_order_acquire))
                return;
            if (! receiptRouteCurrent (command))
                command.lifetime->detached.store (true, std::memory_order_seq_cst);
            if (command.lifetime->detached.load (std::memory_order_seq_cst))
            {
                if (! post && command.pre != nullptr)
                {
                    kirin_hypha_signal_pre_rt_invalidate (command.pre);
                    return;
                }
                if (post && command.post != nullptr && ! command.detachObserved)
                {
                    command.detachObserved = true;
                    kirin_hypha_signal_post_rt_invalidate (command.post);
                    preserveFence();
                    return;
                }
                if (! oldFence) return; // No new output reservation after detach.
                // A real surviving POST may still prove and release its existing quiet tail.
            }
            if (channels < 1 || channels > 2 || audio.getNumChannels() != channels
                || frames < 1 || frames > 4096
                || ((command.post != nullptr) != post))
            {
                if (post && command.post != nullptr) kirin_hypha_signal_post_rt_invalidate (command.post);
                else if (! post && command.pre != nullptr) kirin_hypha_signal_pre_rt_invalidate (command.pre);
                preserveFence();
                return;
            }
            KirinSignalRtFacts facts {};
            facts.prepare_epoch = prepareEpoch;
            facts.route_plan = command.plan;
            facts.route_prepare_epoch = command.preparation;
            facts.exact_pair = command.exactPair;
            facts.callback_ns = callbackNanos;
            facts.capture_offset = command.captureOffset;
            facts.project_position = clock.positionSamples;
            facts.position_valid = clock.hasPosition && clock.clockSource == KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
            facts.rate_hz = rate;
            facts.buffer_frames = command.confirmedBufferFrames;
            facts.frames = static_cast<std::uint32_t> (frames);
            facts.wrapper = wrapper;
            facts.precision = nativePrecision;
            facts.channels = static_cast<std::uint8_t> (channels);
            facts.transport = hostTransport;
            facts.offline = offline ? 2 : 1;
            facts.bypassed = bypassed ? 2 : 1;
            facts.output_reserved = outputReserved ? 1 : 0;
            NativeRenderAuthority::Facts render;
            if (command.renderAuthority->observe (post, clock, render))
            {
                facts.render_source = render.source;
                facts.clock_id = render.clockId;
                facts.clock_epoch = render.epoch;
                facts.render_position = render.position;
                facts.recording = render.recording;
               #if defined (KIRIN_HYPHA_U07Q)
                if (! qualifyReleaseKey (render, post && oldFence, facts)) return;
               #endif
            }
            const auto publishNativeReceipt = [&] (native_receipts::Event event, std::uint32_t written) {
                if (auto* exchange = command.nativeReceipts.get())
                {
                    const native_receipts::Receipt receipt { command.plan, command.preparation, command.exactPair,
                        command.receiptBinding.run, facts.clock_id, facts.clock_epoch, facts.callback_ns,
                        facts.render_position, facts.frames, written, event };
                    return exchange->publish (post ? native_receipts::Producer::post : native_receipts::Producer::pre,
                                              command.receiptWriter, receipt);
                }
                return false;
            };
            auto* first = audio.getWritePointer (0);
            auto* second = channels == 2 ? audio.getWritePointer (1) : nullptr;
            if (! post)
            {
                NativeSample peak = 0;
                bool finite = true;
                for (int frame = 0; frame < frames; ++frame)
                for (int ch = 0; ch < channels; ++ch)
                {
                    const auto value = ch == 0 ? first[frame] : second[frame];
                    finite &= std::isfinite (value);
                    peak = juce::jmax (peak, std::abs (value));
                }
                facts.input_peak = static_cast<float> (peak);
                facts.peak_valid = finite;
                if constexpr (std::is_same_v<NativeSample, double>)
                    outcome.isolated = kirin_hypha_signal_pre_rt_block_f64 (
                        command.pre, &facts, first, second, &outcome.preWrittenFrames) == KIRIN_SIGNAL_RT_WROTE_OR_MUTED;
                else
                    outcome.isolated = kirin_hypha_signal_pre_rt_block (
                        command.pre, &facts, first, second, &outcome.preWrittenFrames) == KIRIN_SIGNAL_RT_WROTE_OR_MUTED;
                if (outcome.preWrittenFrames != 0
                    && (! receiptRouteCurrent (command)
                        || command.lifetime->detached.load (std::memory_order_seq_cst)))
                {
                    // Do not return generated PCM from a callback overlapping native removal.
                    suppressPreOutput (audio, command, outcome);
                }
                if (outcome.preWrittenFrames != 0
                    && ! publishNativeReceipt (native_receipts::Event::preWrote, outcome.preWrittenFrames))
                    suppressPreOutput (audio, command, outcome);
                if (outcome.preWrittenFrames != 0 && outcome.preWrittenFrames <= static_cast<std::uint32_t> (frames)
                    && kirin_hypha_signal_pre_rt_still_active (command.pre) != 0)
                {
                    float writtenPeak = 0.f;
                    for (std::uint32_t k = 0; k < outcome.preWrittenFrames; ++k)
                        writtenPeak = juce::jmax (writtenPeak, static_cast<float> (second == nullptr
                            ? std::abs (first[k]) : juce::jmax (std::abs (first[k]), std::abs (second[k]))));
                    if (std::isfinite (writtenPeak)) command.publishPreReadout (callbackNanos, writtenPeak);
                }
                return;
            }
            for (int frame = 0; frame < frames; ++frame)
            for (int ch = 0; ch < channels; ++ch)
                command.original[static_cast<std::size_t> (frame * channels + ch)] =
                    static_cast<float> (ch == 0 ? first[frame] : second[frame]);
            std::uint8_t result = KIRIN_SIGNAL_RT_PASSIVE;
            if constexpr (std::is_same_v<NativeSample, double>)
                result = kirin_hypha_signal_post_rt_block_f64 (command.post, &facts, command.original.data(), first, second);
            else
                result = kirin_hypha_signal_post_rt_block (command.post, &facts, command.original.data(), first, second);
            if ((result & KIRIN_SIGNAL_RT_CAPTURED) != 0)
                command.captureOffset += static_cast<std::uint64_t> (frames);
            const auto status = result & KIRIN_SIGNAL_RT_STATUS_MASK;
            if (status == KIRIN_SIGNAL_RT_INVALID_BUFFER
               #if defined (KIRIN_HYPHA_U07Q)
                || (status == KIRIN_SIGNAL_RT_PASSIVE && oldFence && holdQualificationFence (command, render, callbackNanos))
               #endif
                )
            {
                preserveFence();
                return;
            }
            outcome.isolated = outcome.postCleared = status != KIRIN_SIGNAL_RT_PASSIVE;
            // Distinguish exact POST clear before PRE starts from captured input
            // after start. Neither is independent observation of the physical output.
            const bool confirmedClear = (result & KIRIN_SIGNAL_RT_CONFIRMED_CLEAR) != 0;
            const bool captured = (result & KIRIN_SIGNAL_RT_CAPTURED) != 0 && outcome.postCleared;
            if (captured || confirmedClear)
                publishNativeReceipt (confirmedClear && captured ? native_receipts::Event::postClearAndCaptured
                    : captured ? native_receipts::Event::postCaptured : native_receipts::Event::postClear, 0);
            command.postFence.store (outcome.isolated, std::memory_order_release);
            outputOwned.store (outcome.isolated, std::memory_order_release);
            if (! outcome.isolated && oldFence)
                command.finished.store (true, std::memory_order_release);
        });
        return outcome;
    }
private:
   #if defined (KIRIN_HYPHA_U07Q)
    static bool qualifyReleaseKey (const NativeRenderAuthority::Facts&, bool, KirinSignalRtFacts&) noexcept;
    static bool holdQualificationFence (const NativeCommand&, const NativeRenderAuthority::Facts&, std::uint64_t) noexcept;
   #endif
    template <typename Sample>
    static void suppressPreOutput (juce::AudioBuffer<Sample>& audio, NativeCommand& command,
                                   BlockOutcome& outcome) noexcept
    {
        // A failed cross-module receipt means the generated native block
        // is not allowed out, even before the next callback observes the close.
        command.lifetime->detached.store (true, std::memory_order_seq_cst);
        audio.clear();
        outcome.isolated = true;
        outcome.preWrittenFrames = 0;
        kirin_hypha_signal_pre_rt_invalidate (command.pre);
    }

    static bool receiptRouteCurrent (const NativeCommand& command) noexcept
    {
        auto* exchange = command.nativeReceipts.get();
        return exchange != nullptr && exchange->currentBinding (
            command.postSide ? native_receipts::Producer::post : native_receipts::Producer::pre,
            command.receiptWriter, command.receiptBinding);
    }
    local_blind::RtPublicationSlot<NativeCommand> commands;
    std::atomic<bool> outputOwned { false };
    std::uint64_t publicationSequence = 0; // sole non-RT publisher
};
}
