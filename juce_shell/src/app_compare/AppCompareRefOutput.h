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
        acknowledgeTrackReturn();
        canSwitch.store (false, std::memory_order_release);
        restart.store (false, std::memory_order_release);
        nextArmOnly.store (false, std::memory_order_release);
        tickSignals.store (0, std::memory_order_release);
        progress.store (0, std::memory_order_release);
        epoch = matchEpoch;
        rate = format.rateHz;
        monitor.configure (format.rateHz);
        restricted.store (false, std::memory_order_release);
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
        observePacket (frame, size);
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
        observePacket (bytes, size);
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
    // Render may only reduce this measured base; never substitute an unverified plan.
    void publishMatch (const MatchPlan& plan) noexcept
    {
        const auto scalar = admissiblePlan (plan, epoch)
            ? static_cast<float> (std::pow (10.0, plan.targetDb * 0.05)) : -1.0f;
        const auto energy = scalar < 0 ? 0.f : static_cast<float> (std::pow (10.0, (plan.referenceLufs + 0.691) / 10));
        matchDisplayEpoch.store (0, std::memory_order_release);
        matchDeficit.store (scalar > 0.f ? static_cast<float> (plan.shortfallDb()) : 0.f, std::memory_order_release);
        matchedEnergy.store (energy, std::memory_order_relaxed);
        capped.store (plan.status == MatchStatus::insufficientHeadroom, std::memory_order_relaxed);
        gain.store (scalar, std::memory_order_release);
        if (scalar > 0.f) matchDisplayEpoch.store (epoch, std::memory_order_release);
    }
    // Display only. Return the initial pair from the same verified publication.
    struct InitialMatchDisplay { float shortfallDb = 0.f, baseGainDb = 0.f; bool known = false; };
    InitialMatchDisplay initialMatchDisplay (std::uint64_t candidate) const noexcept
    {
        if (! candidate || matchDisplayEpoch.load (std::memory_order_acquire) != candidate) return {};
        const auto revision = selectionRevision.load (std::memory_order_acquire);
        const auto deficit = matchDeficit.load (std::memory_order_acquire);
        const auto scalar = gain.load (std::memory_order_acquire);
        if (! armed() || mustRestartMatch() || nextArmOnly.load (std::memory_order_acquire) || scalar <= 0.f
            || selectionRevision.load (std::memory_order_acquire) != revision
            || matchDisplayEpoch.load (std::memory_order_acquire) != candidate) return {};
        return { deficit, 20.f * std::log10 (scalar), true };
    }
    float matchShortfallDb (std::uint64_t candidate) const noexcept
    {
        return initialMatchDisplay (candidate).shortfallDb;
    }
    float peakShortfallDb (std::uint64_t candidate) const noexcept
    {
        const auto revision = selectionRevision.load (std::memory_order_acquire);
        if (! candidate || matchDisplayEpoch.load (std::memory_order_acquire) != candidate
            || observedOutputEpoch() != candidate || ! appSignal()) return 0.f;
        const auto power = peakPower.load (std::memory_order_relaxed);
        return selectionRevision.load (std::memory_order_acquire) == revision
            && observedOutputEpoch() == candidate && power > 0.f && power < 1.f
                ? -10.f * std::log10 (power) : 0.f;
    }
    // Message thread: leave E synchronously, even while the asynchronous owner
    // is preparing the source or the control mailbox is busy. Do not clear an
    // already published, verified match. Re-enter only on an explicit request.
    void chooseApp (bool on) noexcept
    {
        if (on) { intent.store (true, std::memory_order_release); return; }
        intent.store (false, std::memory_order_release);
        if (gain.load (std::memory_order_acquire) < 0.f)
            restart.store (true, std::memory_order_release);
        selectionRevision.fetch_add (1, std::memory_order_acq_rel);
    }
    void chooseDifferentApp() noexcept
    {
        // Changing the source must never re-enable a paused, older match.
        nextArmOnly.store (true, std::memory_order_release);
        intent.store (true, std::memory_order_release);
        selectionRevision.fetch_add (1, std::memory_order_acq_rel);
    }
    bool wantsApp() const noexcept
    {
        return intent.load (std::memory_order_acquire) && ! nextArmOnly.load (std::memory_order_acquire);
    }
    // Presentation is not a selection. A closing, replaced editor cannot
    // suspend its successor. Only the flag is observed by worker and audio.
    void setMatchViewPresented (bool visible, const void* editor) noexcept
    {
        if (! visible && presentingEditor != editor) return;
        presentingEditor = visible ? editor : nullptr;
        matchHidden.store (! visible, std::memory_order_release);
    }
    bool matchViewHidden() const noexcept { return matchHidden.load (std::memory_order_acquire); }
    bool mustRestartMatch() const noexcept { return restart.load (std::memory_order_acquire); }
    bool canRender() const noexcept { return wantsApp() && ! mustRestartMatch(); }

    // Sole measurement worker. Fence one interrupted writer without waiting on
    // the audio thread. Flush old pairs before admitting the next attempt.
    bool discardInterruptedPairs() noexcept
    {
        const EndpointAccess access (endpointBusy);
        if (! access.owns || ! matchQueue) return false;
        matchQueue->consume ([] (const auto&) {});
        audioReader.reset();
        tickSignals.store (0, std::memory_order_release);
        progress.store (0, std::memory_order_release);
        gain.store (-1.f, std::memory_order_release);
        restart.store (false, std::memory_order_release);
        return true;
    }
    // Display only. Read both accepted windows from one tick; a complete
    // window on either side is not a published gain or an observed output.
    struct Progress { std::uint8_t percent, dawTicks, appTicks; };
    Progress matchProgress() const noexcept
    {
        if (! armed() || mustRestartMatch()) return {};
        const bool published = gain.load (std::memory_order_acquire) >= 0.f;
        const auto pair = progress.load (std::memory_order_acquire);
        const auto dawTicks = pair & 0xffu, appTicks = (pair >> 8) & 0xffu;
        const auto accepted = (dawTicks + appTicks) / 2;
        const auto percent = published ? 100u : std::min (99u, accepted * 100u / matchWindowTicks);
        return {static_cast<std::uint8_t> (percent), static_cast<std::uint8_t> (dawTicks),
                static_cast<std::uint8_t> (appTicks)};
    }
    std::uint8_t matchPercent() const noexcept { return matchProgress().percent; }
    // Read the same DAW input before B/E can replace it. Do not use Watch's
    // three-second silence hold or retain any samples for a signal indicator.
    void noteDAW (const float* const* input, int channels, int frames, bool live) noexcept
    {
        bool signal = false;
        if (live && input && channels > 0 && channels <= 2 && frames > 0 && frames <= RefBlockReader::maxFrames)
            for (int ch = 0; ch < channels && ! signal; ++ch)
                if (input[ch])
                    for (int i = 0; i < frames && ! signal; ++i)
                        signal = std::isfinite (input[ch][i]) && input[ch][i] != 0.f;
        dawPresent.store (signal, std::memory_order_release);
    }
    // Written by the sole worker after both sides of one 100 ms tick were
    // considered. No count is inferred from packets, callbacks or wall time.
    void noteMatchTick (bool a, bool e, unsigned dawTicks, unsigned appTicks) noexcept
    {
        tickSignals.store (4u | (a ? 1u : 0u) | (e ? 2u : 0u), std::memory_order_release);
        static_assert (matchWindowTicks == 100, "Each displayed tick is one percent.");
        progress.store (dawTicks | (appTicks << 8), std::memory_order_release);
    }
    unsigned pairedSignals() const noexcept
    {
        return armed() && canRender() && gain.load (std::memory_order_acquire) < 0.f
            ? tickSignals.load (std::memory_order_acquire) : 0;
    }
    bool dawSignal() const noexcept
    {
        const auto tick = pairedSignals();
        return tick ? (tick & 1u) != 0 : dawPresent.load (std::memory_order_acquire);
    }
    bool monitorLimited() const noexcept
    { return observedOutputEpoch() != 0 && restricted.load (std::memory_order_acquire); }
    bool appSignal() const noexcept
    {
        if (observedOutputEpoch()) return ! waitingForApp.load (std::memory_order_acquire);
        const auto tick = pairedSignals();
        return tick ? (tick & 2u) != 0 : armed() && appPresent.load (std::memory_order_acquire);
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
    // TRACK cannot be undone by a later 2MIX callback. The worker must first
    // consume the return as listenA, without touching the matched gain.
    void confirmListening() noexcept { canSwitch.store (true, std::memory_order_release); }
    void returnForTrack() noexcept
    {
        if (armed() && canSwitch.load (std::memory_order_acquire))
        {
            trackReturn.store (true, std::memory_order_release);
            select (false);
        }
    }
    bool pendingTrackReturn() const noexcept { return trackReturn.load (std::memory_order_acquire); }
    void acknowledgeTrackReturn() noexcept { trackReturn.store (false, std::memory_order_release); }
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
        if (! armed() || ! canRender() || ! selected.load (std::memory_order_acquire)
            || state.load (std::memory_order_acquire) != State::audioValid)
            return 0;
        const auto revision = observedRevision.load (std::memory_order_acquire);
        const auto previousEpoch = outputEpoch.load (std::memory_order_acquire);
        return revision == selectionRevision.load (std::memory_order_acquire) ? previousEpoch : 0;
    }
    // Audio thread: another exclusive route returned without calling render.
    void noteHostBlockWithoutApp() noexcept
    {
        dawPresent.store (false, std::memory_order_release);
        noteOutput (0);
    }
    void stop() noexcept
    {
        active.store (false, std::memory_order_release);
        matchDisplayEpoch.store (0, std::memory_order_release);
        dawPresent.store (false, std::memory_order_release);
        appPresent.store (false, std::memory_order_release);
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
        bool twoMix = true;
    };
    static constexpr bool allowed (Callback c) noexcept
    {
        using namespace output_owner;
        // render() runs inside this live POST callback. Transport play is not
        // a liveness test: stopped hosts may continue to request real output.
        return c.twoMix && ! c.offline && ! c.bypassed && ! c.hostRecording && ! c.otherOutput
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
        if (! callback.twoMix) returnForTrack();
        const float attenuation = gain.load (std::memory_order_acquire);
        if (! canRender() || pendingTrackReturn() || ! selected.load (std::memory_order_acquire) || ! allowed (callback)
            || state.load (std::memory_order_acquire) != State::audioValid
            || ! out || channels < 1 || channels > 2 || frames < 1 || hostRate != rate
            || ! std::isfinite (attenuation) || ! (attenuation > 0.0f || (attenuation == -1.0f && matchQueue)))
        { audioReader.drain (*receiver, nowNs); return noOutput(); }
        for (int ch = 0; ch < channels; ++ch)
            if (! out[ch]) { audioReader.reset(); return noOutput(); }
        const bool complete = audioReader.assemble (*receiver, frames, channels, nowNs);
        if (! complete || attenuation < 0.0f)
        {
            if (complete && matchQueue && ! matchViewHidden() && canRender() && armed()
                && selectionRevision.load (std::memory_order_acquire) == revision
                && validPair (out, frames, channels))
                matchQueue->copy (out, audioReader, frames, channels, static_cast<int> (rate));
            return noOutput();
        }
        // No PCM filter state may bridge an underrun; keep the conservative
        // volume envelope and 3s energy while this exact MATCH still owns E.
        if (monitorEpoch != epoch || monitorRevision != revision || monitorChannels != channels)
        {
            monitor.reset();
            monitorEpoch = epoch; monitorRevision = revision; monitorChannels = channels;
            quietFrames = 0;
        }
        else if (! observedOutputEpoch()) { monitor.discontinuePcm(); quietFrames = 0; }
        // An actual second of consecutive silent E (not missing callbacks).
        int trailing = 0;
        for (; trailing < frames; ++trailing)
        {
            const auto first = (frames - trailing - 1) * channels;
            if (audioReader.sample (first) != 0.f || (channels == 2 && audioReader.sample (first + 1) != 0.f)) break;
        }
        quietFrames = std::min (static_cast<unsigned> (rate),
                                (trailing == frames ? quietFrames : 0u) + static_cast<unsigned> (trailing));
        const auto reducing = monitor.inspect (audioReader, frames, channels, attenuation,
                                               matchedEnergy.load (std::memory_order_relaxed),
                                               capped.load (std::memory_order_relaxed), trailing != frames);
        beforeOutput(); // release the pre-audition observer before touching the buffer
        // Stop retires active first; the later selection/state changes are separate.
        if (! canRender() || pendingTrackReturn() || ! selected.load (std::memory_order_acquire)
            || state.load (std::memory_order_acquire) != State::audioValid
            || selectionRevision.load (std::memory_order_acquire) != revision
            || gain.load (std::memory_order_acquire) != attenuation
            || ! audioReader.current (*receiver, nowNs) || ! armed())
        { audioReader.reset(); return noOutput(); }
        for (int i = 0; i < frames; ++i)
            for (int ch = 0; ch < channels; ++ch)
                out[ch][i] = monitor.output (audioReader.sample (i * channels + ch), i);
        waitingForApp.store (quietFrames >= rate, std::memory_order_release);
        restricted.store (reducing, std::memory_order_release);
        peakPower.store (monitor.peakPowerRatio(), std::memory_order_relaxed);
        noteOutput (epoch);
        if (observedRevision.load (std::memory_order_relaxed) != revision)
            observedRevision.store (revision, std::memory_order_release);
        return true;
    }

private:
    // Test only this identical, already-authorized A/E pair. The last packet's
    // indicator can refer to another block after split/merge or underflow.
    bool validPair (float* const* input, int frames, int channels) noexcept
    {
        for (int i = 0; i < frames; ++i)
            for (int ch = 0; ch < channels; ++ch)
            {
                const auto x = input[ch][i], y = audioReader.sample (i * channels + ch);
                if (! std::isfinite (x) || ! std::isfinite (y)) return false;
            }
        return true;
    }

    void observePacket (const std::uint8_t* bytes, std::size_t size) noexcept
    {
        namespace wire = kirin::app_compare::wire;
        wire::Audio audio {};
        bool audible = false;
        if (wire::decodeAudio (bytes, size, audio) == wire::Error::none)
            for (std::size_t i = 0; i < audio.pcmBytes && ! audible; i += 4)
                audible = (wire::load32 (audio.pcm + i) & 0x7fffffffu) != 0;
        appPresent.store (audible, std::memory_order_release);
    }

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
    AppMonitor<RefBlockReader::maxFrames> monitor;
    std::uint64_t monitorEpoch = 0, monitorRevision = 0; // endpointBusy, or quiescent
    int monitorChannels = 0;
    std::atomic<float> matchedEnergy { 0 }, matchDeficit { 0 }, peakPower { 1 };
    std::atomic<std::uint64_t> matchDisplayEpoch { 0 };
    std::atomic<bool> capped { false }, restricted { false };
    const std::unique_ptr<Capture> receiver;
    RefBlockReader audioReader;
    std::unique_ptr<PostAppMatchQueue> matchQueue;
    std::uint64_t epoch = 0;
    static_assert (std::atomic<unsigned>::is_always_lock_free);
    std::atomic<unsigned> progress { 0 }, tickSignals { 0 };
    unsigned quietFrames = 0;
    std::atomic<bool> waitingForApp { false };
    const void* presentingEditor = nullptr; // editor thread only; never dereferenced
    std::atomic<bool> matchHidden { false };
    std::atomic<bool> dawPresent { false }, appPresent { false };
    double rate = 0.0;
    std::atomic<State> state { State::idle };
    std::atomic<std::uint64_t> outputEpoch { 0 }, selectionRevision { 1 }, observedRevision { 0 };
    std::atomic<float> gain { -1.0f };
    std::atomic<bool> endpointBusy { false }, trackReturn { false }, canSwitch { false };
    std::atomic<bool> intent { true }, restart { false }, nextArmOnly { false };
    std::atomic<bool> active { false }, selected { false }, productPrimed { false };
};
}
