#pragma once
#include "AppCompareRefBlockReader.h"
#include "../OutputOwnership.h"
#include "AppCompareMatch.h"
#include "PostAppMatchQueue.h"
#include <new>
#include <memory>

namespace hypha::app_compare
{
// Test-candidate only. The attached private transport owns the one producer;
// this POST callback owns the consumer. No saved project state or global socket.
class RefOutput final
{
public:
    using Capture = RefBlockReader::Capture;
    using Format = Capture::Format;
    using State = kirin::app_compare::wire::State;
    // Allocated by the owner off the audio thread, never during publication or rendering.
    explicit RefOutput (bool retainPartial = false)
        : receiver (std::make_unique<Capture>()), audioReader (retainPartial) {}
    bool armQuiescent (const Format& format, std::uint64_t matchEpoch, bool measure = false) noexcept
    {
        const EndpointAccess access (endpointBusy);
        if (! access.owns) return false; // RT reader can finish; worker retries its existing turn.
        stop();
        state.store (State::idle, std::memory_order_relaxed);
        audioReader.reset(); // allowed only while both endpoints are quiescent
        matchQueue.reset (measure ? new (std::nothrow) PostAppMatchQueue() : nullptr);
        if (measure && ! matchQueue) return false;
        epoch = matchEpoch;
        rate = format.rateHz;
        const auto valid = epoch != 0 && receiver->armQuiescent (format);
        productPrimed.store (false, std::memory_order_relaxed);
        active.store (valid, std::memory_order_release);
        return valid;
    }

    bool input (const std::uint8_t* frame, std::size_t size, std::uint64_t nowNs) noexcept
    {
        using namespace kirin::app_compare;
        wire::Control control;
        if (wire::decodeControl (frame, size, control) == wire::Error::none)
        {
            if (! receiver->handleControl (control)) { stop(); return false; }
            state.store (control.state, std::memory_order_release);
            if (control.state != State::audioValid)
            {
                select (false);
                gain.store (-1.0f, std::memory_order_release);
            }
            return true;
        }
        if (state.load (std::memory_order_acquire) != State::audioValid
            || ! receiver->submit (frame, size, nowNs)) { stop(); return false; }
        return true;
    }

    // The authenticated product worker has separately admitted the source,
    // OS consent and format. A fresh complete block, not a helper hello or an
    // arbitrary state packet, primes the audition. This never selects E.
    bool inputFirstApprovedProductFrame (std::uint64_t candidate, const std::uint8_t* bytes,
                                         std::size_t size, std::uint64_t nowNs) noexcept
    {
        if (! armedForIngress (candidate) || selected.load (std::memory_order_acquire)
            || productPrimed.load (std::memory_order_acquire)
            || state.load (std::memory_order_acquire) != State::idle)
            return false;
        if (! receiver->submit (bytes, size, nowNs)) { stop(); return false; }
        state.store (State::audioValid, std::memory_order_release);
        productPrimed.store (true, std::memory_order_release);
        return true;
    }

    bool productFrameAccepted (std::uint64_t candidate) const noexcept
    {
        return armedForIngress (candidate) && productPrimed.load (std::memory_order_acquire)
            && state.load (std::memory_order_acquire) == State::audioValid;
    }

    PostAppMatchQueue* matchInput (std::uint64_t candidate) noexcept
    {
        return productFrameAccepted (candidate) ? matchQueue.get() : nullptr;
    }

    void releaseMatchInputQuiescent() noexcept
    {
        const EndpointAccess access (endpointBusy);
        if (access.owns && ! armed()) matchQueue.reset();
    }

    // One non-RT producer publishes the matching worker's epoch-validated plan.
    // The callback only applies a bounded scalar, never performs measurement.
    void publishMatch (const MatchPlan& plan) noexcept
    {
        const auto scalar = admissiblePlan (plan, epoch)
            ? static_cast<float> (std::pow (10.0, plan.targetDb * 0.05)) : -1.0f;
        gain.store (scalar, std::memory_order_release);
    }
    bool frameExpired() const noexcept
    { return receiver->invalidReason() == kirin::app_compare::Invalid::deadline; }

    bool armed() const noexcept { return active.load (std::memory_order_acquire); }
    // A missed host heartbeat does not prove its reader finished. An inactive
    // callback cannot enter the reader, and only a quiescent endpoint can rearm.
    bool readerFenced() const noexcept
    { return ! armed() && ! endpointBusy.load (std::memory_order_acquire); }
    // Used by the one non-RT ingress owner, serialized with quiescent arm.
    // A delayed worker for an earlier epoch cannot stop or feed a new arm.
    bool armedForIngress (std::uint64_t candidate) const noexcept
    {
        return candidate != 0 && armed() && candidate == epoch;
    }
    void select (bool app) noexcept
    {
        if (selected.load (std::memory_order_acquire) == app)
            return;
        // A new selection cannot reuse a block witnessed before deselection.
        selectionRevision.fetch_add (1, std::memory_order_acq_rel);
        selected.store (app, std::memory_order_release);
    }
    // Control-thread evidence only. The caller still checks the host callback
    // heartbeat and its current private lifetime before showing "listening".
    std::uint64_t observedOutputEpoch() const noexcept
    {
        if (! armed() || ! selected.load (std::memory_order_acquire)
            || state.load (std::memory_order_acquire) != State::audioValid)
            return 0;
        const auto revision = observedRevision.load (std::memory_order_acquire);
        const auto previousEpoch = outputEpoch.load (std::memory_order_acquire);
        return revision == selectionRevision.load (std::memory_order_acquire) ? previousEpoch : 0;
    }
    // Audio thread: another exclusive route returned without calling render.
    void noteHostBlockWithoutApp() noexcept { noteOutput (0); }
    void stop() noexcept
    {
        active.store (false, std::memory_order_release);
        productPrimed.store (false, std::memory_order_release);
        outputEpoch.store (0, std::memory_order_release);
        select (false);
        gain.store (-1.0f, std::memory_order_release);
        receiver->invalidate (kirin::app_compare::Invalid::disconnected);
    }

    struct Callback
    {
        bool playing, offline, bypassed, hostRecording, otherOutput;
        output_owner::States states;
    };
    static constexpr bool allowed (Callback c) noexcept
    {
        using namespace output_owner;
        return c.playing && ! c.offline && ! c.bypassed && ! c.hostRecording && ! c.otherOutput
            && ! has (c.states, output_owner::State::offline) && ! has (c.states, output_owner::State::bypass)
            && ! has (c.states, output_owner::State::audition) && ! has (c.states, output_owner::State::referenceLowered)
            && ! has (c.states, output_owner::State::referenceReturning)
            && decide (Activity::audition, c.states).verdict == Verdict::allow;
    }

    // Called at the REF output point AFTER A measurement and observation. A
    // rejected block leaves the incoming planar buffer wholly untouched.
    template<class BeforeOutput>
    bool render (float* const* out, int channels, int frames, double hostRate,
                 std::uint64_t nowNs, Callback callback, BeforeOutput beforeOutput) noexcept
    {
        if (! armed()) return false;
        const EndpointAccess access (endpointBusy);
        if (! access.owns || ! armed()) return false; // no lock or wait on the audio thread
        const auto revision = selectionRevision.load (std::memory_order_acquire);
        const float attenuation = gain.load (std::memory_order_acquire);
        if (! selected.load (std::memory_order_acquire) || ! allowed (callback)
            || state.load (std::memory_order_acquire) != State::audioValid
            || ! out || channels < 1 || channels > 2 || frames < 1 || hostRate != rate
            || ! ((attenuation >= 0.0f && attenuation <= 1.0f) || (attenuation < 0.0f && matchQueue)))
        { audioReader.drain (*receiver, nowNs); return noOutput(); }
        for (int ch = 0; ch < channels; ++ch)
            if (! out[ch]) { audioReader.reset(); return noOutput(); }
        const bool complete = audioReader.assemble (*receiver, frames, channels, nowNs);
        if (! complete || attenuation < 0.0f)
        {
            if (complete && matchQueue && armed() && selectionRevision.load (std::memory_order_acquire) == revision)
                matchQueue->copy (out, audioReader, frames, channels, static_cast<int> (rate));
            return noOutput();
        }
        beforeOutput(); // release the pre-audition observer before touching the buffer
        // Stop retires active first; the later selection/state changes are separate.
        if (! selected.load (std::memory_order_acquire)
            || state.load (std::memory_order_acquire) != State::audioValid
            || selectionRevision.load (std::memory_order_acquire) != revision
            || gain.load (std::memory_order_acquire) != attenuation
            || ! audioReader.current (*receiver, nowNs) || ! armed())
        { audioReader.reset(); return noOutput(); }
        for (int i = 0; i < frames; ++i)
            for (int ch = 0; ch < channels; ++ch)
                out[ch][i] = audioReader.sample (i * channels + ch) * attenuation;
        noteOutput (epoch);
        if (observedRevision.load (std::memory_order_relaxed) != revision)
            observedRevision.store (revision, std::memory_order_release);
        return true;
    }

private:
    struct EndpointAccess
    {
        explicit EndpointAccess (std::atomic<bool>& state) noexcept
            : busy (state), owns (! busy.exchange (true, std::memory_order_acquire)) {}
        ~EndpointAccess() { if (owns) busy.store (false, std::memory_order_release); }
        EndpointAccess (const EndpointAccess&) = delete;
        EndpointAccess& operator= (const EndpointAccess&) = delete;
        std::atomic<bool>& busy;
        const bool owns;
    };

    static_assert (std::atomic<float>::is_always_lock_free
                   && std::atomic<bool>::is_always_lock_free && std::atomic<State>::is_always_lock_free
                   && std::atomic<std::uint64_t>::is_always_lock_free);
    void noteOutput (std::uint64_t value) noexcept
    {
        if (outputEpoch.load (std::memory_order_relaxed) != value)
            outputEpoch.store (value, std::memory_order_release);
    }
    bool noOutput() noexcept { noteOutput (0); return false; }
    const std::unique_ptr<Capture> receiver;
    RefBlockReader audioReader;
    std::unique_ptr<PostAppMatchQueue> matchQueue;
    std::uint64_t epoch = 0;
    double rate = 0.0;
    std::atomic<State> state { State::idle };
    std::atomic<std::uint64_t> outputEpoch { 0 }, selectionRevision { 1 }, observedRevision { 0 };
    std::atomic<float> gain { -1.0f };
    std::atomic<bool> endpointBusy { false };
    std::atomic<bool> active { false }, selected { false }, productPrimed { false };
};
}
