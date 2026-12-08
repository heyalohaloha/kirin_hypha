#pragma once
#include "AppCompareRefBlockReader.h"
#include "../OutputOwnership.h"
#include "AppCompareMatch.h"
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
    bool armQuiescent (const Format& format, std::uint64_t matchEpoch) noexcept
    {
        stop();
        state.store (State::idle, std::memory_order_relaxed);
        audioReader.reset(); // allowed only while both endpoints are quiescent
        epoch = matchEpoch;
        rate = format.rateHz;
        const auto valid = epoch != 0 && receiver->armQuiescent (format);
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
                selected.store (false, std::memory_order_release);
                gain.store (-1.0f, std::memory_order_release);
            }
            return true;
        }
        if (state.load (std::memory_order_acquire) != State::audioValid
            || ! receiver->submit (frame, size, nowNs)) { stop(); return false; }
        return true;
    }

    // One non-RT producer publishes the matching worker's epoch-validated plan.
    // The callback only applies a bounded scalar, never performs measurement.
    void publishMatch (const MatchPlan& plan) noexcept
    {
        const auto scalar = admissiblePlan (plan, epoch)
            ? static_cast<float> (std::pow (10.0, plan.targetDb * 0.05)) : -1.0f;
        gain.store (scalar, std::memory_order_release);
    }
    bool armed() const noexcept { return active.load (std::memory_order_acquire); }
    void select (bool app) noexcept { selected.store (app, std::memory_order_release); }
    void stop() noexcept
    {
        active.store (false, std::memory_order_release);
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
        const float attenuation = gain.load (std::memory_order_acquire);
        if (! selected.load (std::memory_order_acquire) || ! allowed (callback)
            || state.load (std::memory_order_acquire) != State::audioValid
            || ! out || channels < 1 || channels > 2 || frames < 1 || hostRate != rate
            || ! (attenuation >= 0.0f && attenuation <= 1.0f))
        { audioReader.drain (*receiver, nowNs); return false; }
        for (int ch = 0; ch < channels; ++ch)
            if (! out[ch]) { audioReader.reset(); return false; }
        if (! audioReader.assemble (*receiver, frames, channels, nowNs)) return false;
        beforeOutput(); // release the pre-audition observer before touching the buffer
        if (! selected.load (std::memory_order_acquire)
            || state.load (std::memory_order_acquire) != State::audioValid
            || gain.load (std::memory_order_acquire) != attenuation
            || ! audioReader.current (*receiver, nowNs))
        { audioReader.reset(); return false; }
        for (int i = 0; i < frames; ++i)
            for (int ch = 0; ch < channels; ++ch)
                out[ch][i] = audioReader.sample (i * channels + ch) * attenuation;
        return true;
    }

private:
    static_assert (std::atomic<float>::is_always_lock_free
                   && std::atomic<bool>::is_always_lock_free && std::atomic<State>::is_always_lock_free);
    const std::unique_ptr<Capture> receiver;
    RefBlockReader audioReader;
    std::uint64_t epoch = 0;
    double rate = 0.0;
    std::atomic<State> state { State::idle };
    std::atomic<float> gain { -1.0f };
    std::atomic<bool> active { false }, selected { false };
};
}
