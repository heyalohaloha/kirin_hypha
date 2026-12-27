#pragma once
#include "PostAppInPlaceMatch.h"
#include "AppCompareRefBlockReader.h"
#include "../OutputOwnership.h"
#include "AppCompareMatch.h"
#include "AppCompareSwitchFade.h"
#include "PostAppMatchQueue.h"
#include <type_traits>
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
    bool armQuiescent (const Format& format, std::uint64_t matchEpoch, bool measure = false,
                       std::uint64_t generation = 0) noexcept
    {
        const EndpointAccess access (endpointBusy);
        if (! access.owns) return false; // RT reader can finish; worker retries its existing turn.
        stop();
        state.store (State::idle, std::memory_order_relaxed);
        audioReader.reset(); // allowed only while both endpoints are quiescent
        matchQueue.reset (measure ? new (std::nothrow) PostAppMatchQueue() : nullptr);
        keepsPairs.store (matchQueue != nullptr, std::memory_order_release);
        if (measure && ! matchQueue) return false;
        acknowledgeTrackReturn();
        canSwitch.store (false, std::memory_order_release);
        restart.store (false, std::memory_order_release);
        nextArmOnly.store (false, std::memory_order_release);
        existingMatch.reset();
        tickSignals.store (0, std::memory_order_release);
        progress.store (0, std::memory_order_release);
        recentMatchInput.reset (format.maximumAgeNs);
        if (matchEpoch != epoch.load()) heardEpoch.store (0, std::memory_order_release);
        epoch.store (matchEpoch, std::memory_order_release);
        armedGeneration.store (generation, std::memory_order_release);
        rate = format.rateHz;
        staleFrames.store (format.rateHz * 3u / 10u, std::memory_order_relaxed); // 300 ms
        if (appLive) leaveApp(); // no callback ran since the last App block
        owesFade.store (fade.pending() || silenced, std::memory_order_release);
        monitor.configure (format.rateHz); quietFrames = 0;
        restricted.store (false, std::memory_order_release);
        const auto valid = matchEpoch != 0 && receiver->armQuiescent (format);
        productPrimed.store (false, std::memory_order_relaxed);
        active.store (valid, std::memory_order_release);
        return valid;
    }

    #include "AppCompareRefIngress.h"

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
        if (! access.owns || armed()) return;
        keepsPairs.store (false, std::memory_order_release);
        matchQueue.reset();
    }

    #include "AppCompareRefExistingMatch.h"

    // Message thread: leave E synchronously, even while the asynchronous owner is preparing the source or the control
    // mailbox is busy. Do not clear an already published, verified match. Re-enter only on an explicit request.
    void chooseApp (bool on) noexcept
    {
        if (on) { intent.store (true, std::memory_order_release); return; }
        intent.store (false, std::memory_order_release);
        existingMatch.leave(); // the standing match is kept
        receiver->retirePublished();
        if (gain.load (std::memory_order_acquire) < 0.f)
            restart.store (true, std::memory_order_release);
        selectionRevision.fetch_add (1, std::memory_order_acq_rel);
    }
    void chooseDifferentApp() noexcept
    {
        existingMatch.leave();
        // Changing the source must never re-enable a paused, older match.
        nextArmOnly.store (true, std::memory_order_release);
        intent.store (true, std::memory_order_release);
        selectionRevision.fetch_add (1, std::memory_order_acq_rel);
    }
    // Worker: changes only when the receiver dropped what it held, so the rate converter drops its
    // look-back too; a plain selection (the first select(true)) keeps the continuous input (v392l).
    std::uint64_t choiceRevisionForWorker() const noexcept { return receiver->choice(); }
    bool wantsApp() const noexcept
    {
        return ! nextArmOnly.load (std::memory_order_acquire) && intent.load (std::memory_order_acquire);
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
    // A standing match goes on listening to both sides, whichever of them is heard.
    bool wantsMatchInput() const noexcept
    {
        return ! nextArmOnly.load (std::memory_order_acquire)
            && (gain.load (std::memory_order_acquire) > 0.f || (wantsApp() && selected.load (std::memory_order_acquire)));
    }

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
    // The match that plays, or the first one on its way.
    Progress matchProgress() const noexcept
    {
        if (! armed() || mustRestartMatch()) return {};
        constexpr auto all = static_cast<std::uint8_t> (matchWindowTicks);
        return gain.load (std::memory_order_acquire) >= 0.f ? Progress {all, all, all} : windowsCollected();
    }
    std::uint8_t matchPercent() const noexcept { return matchProgress().percent; }
    // Read the same DAW input before B/E can replace it. Do not use Watch's
    // three-second silence hold or retain any samples for a signal indicator.
    void noteDAW (const float* const* input, int channels, int frames, bool live) noexcept {
        if (live && frames == 0 && channels > 0 && channels <= 2) return;
        if (frames > 0) heardFrames.fetch_add (static_cast<std::uint64_t> (frames), std::memory_order_relaxed);
        bool signal = false;
        if (live && input && channels > 0 && channels <= 2 && frames > 0 && frames <= RefBlockReader::maxFrames)
            for (int ch = 0; ch < channels && ! signal; ++ch)
                if (input[ch])
                    for (int i = 0; i < frames && ! signal; ++i)
                        signal = std::isfinite (input[ch][i]) && std::abs (input[ch][i]) > 1.0e-4f; // dither alone is no sound to match with
        dawPresent.store (signal, std::memory_order_release);
    }
    // Written by the sole worker after both sides of one 100 ms tick were
    // considered. No count is inferred from packets, callbacks or wall time.
    void noteMatchTick (bool a, bool e, unsigned dawTicks, unsigned appTicks, unsigned press = 0) noexcept
    {
        noteWaitingTick (press, a, e);
        static_assert (matchWindowTicks == 100, "Each displayed tick is one percent.");
        progress.store (dawTicks | (appTicks << 8), std::memory_order_release);
    }
    // The first match begins again: no progress, and no interval of the new measurement has been heard yet.
    void noteMatchBegunAgain() noexcept
    { tickSignals.store (0, std::memory_order_release); progress.store (0, std::memory_order_release); }
    // The last interval's sides only, for the press they were kept for. The standing match stays as it is.
    void noteWaitingTick (unsigned press, bool a, bool e) noexcept // `press` has 29 bits
    {
        tickAt.store (heardFrames.load (std::memory_order_relaxed), std::memory_order_relaxed);
        tickSignals.store ((press << 3) | 4u | (a ? 1u : 0u) | (e ? 2u : 0u), std::memory_order_release);
    }
    unsigned pairedSignals (std::uint64_t waitingFor = 0) const noexcept
    {
        const auto turn = rematchTurn (waitingFor); // an answer to an earlier press is not one to this
        const bool open = turn.waiting() || turn.measuring();
        const auto tick = armed() && ! mustRestartMatch() && (open || (wantsMatchInput() && gain.load (std::memory_order_acquire) < 0.f))
            ? tickSignals.load (std::memory_order_acquire) : 0;
        return tick && (! open || tick >> 3 == turn.press) && recent (tickAt) ? tick & 7u : 0; // a pair that stopped coming says nothing about now
    }
    // Every DAW block says so itself; the App side's pair result never stands in for it.
    bool dawSignal() const noexcept { return dawPresent.load (std::memory_order_acquire); }
    bool monitorLimited() const noexcept
    { return observedOutputEpoch() != 0 && restricted.load (std::memory_order_acquire); }
    bool appSignal() const noexcept
    {
        if (observedOutputEpoch()) return ! waitingForApp.load (std::memory_order_acquire);
        const auto tick = pairedSignals();
        return tick ? (tick & 2u) != 0 : armed() && appPresent.load (std::memory_order_acquire) == selectionRevision.load (std::memory_order_acquire) && recent (appAt);
    }
    bool discardBufferedAfterSourceGap (std::uint64_t candidate) noexcept
    { return armedForIngress (candidate) && receiver->discardBufferedAfterSourceGap(); }

    void expireFrame() noexcept { receiver->invalidate (kirin::app_compare::Invalid::deadline); stop(); }
    bool frameExpired() const noexcept
    { return receiver->invalidReason() == kirin::app_compare::Invalid::deadline; }

    bool preparedFor (std::uint64_t generation) const noexcept
    { return armed() && armedGeneration.load (std::memory_order_acquire) == generation; }
    bool armed() const noexcept { return active.load (std::memory_order_acquire); }
    // A missed host heartbeat does not prove its reader finished. An inactive
    // callback cannot enter the reader, and only a quiescent endpoint can rearm.
    bool readerFenced() const noexcept
    { return ! armed() && ! endpointBusy.load (std::memory_order_acquire); }
    // Used by the one non-RT ingress owner, serialized with quiescent arm.
    // A delayed worker for an earlier epoch cannot stop or feed a new arm.
    bool armedForIngress (std::uint64_t candidate) const noexcept
    {
        return candidate != 0 && armed()
            && candidate == epoch.load (std::memory_order_acquire) && armed();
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
        if (selected.load (std::memory_order_acquire) == app) return;
        if (! app) receiver->retirePublished();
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
    // APP really replaced the DAW's sound in this comparison. Set once, never withdrawn.
    bool everHeard (std::uint64_t generation) const noexcept
    { return generation != 0 && heardEpoch.load (std::memory_order_acquire) == generation; }
    // Audio thread: another exclusive route returned without calling render.
    void discardQueuedAudio (std::uint64_t nowNs) noexcept
    {
        if (! armed()) return;
        const EndpointAccess access (endpointBusy);
        if (access.owns && armed()) audioReader.drain (*receiver, nowNs);
    }
    // silent: the caller cleared the block, because the App stays chosen.
    void noteHostBlockWithoutApp (bool silent = false) noexcept
    {
        dawPresent.store (false, std::memory_order_release);
        cutRequested.store (silent ? Cut::toSilence : Cut::toDaw, std::memory_order_release);
        playsSilence.store (silent, std::memory_order_release); // a bypassed block is the DAW
        noteOutput (0);
    }
    void stop() noexcept
    {
        active.store (false, std::memory_order_release);
        matchDisplayEpoch.store (0, std::memory_order_release);
        dawPresent.store (false, std::memory_order_release);
        appPresent.store (0, std::memory_order_release);
        productPrimed.store (false, std::memory_order_release);
        outputEpoch.store (0, std::memory_order_release);
        select (false);
        gain.store (-1.0f, std::memory_order_release);
        receiver->invalidate (kirin::app_compare::Invalid::disconnected);
    }

    struct NativeWrite
    {
        bool wrote {};
        std::uint32_t lease {};
        std::uint64_t capture {}, revision {}, generation {}, format {};
        bool fromSilence {}; // even a DAW sample that rounds to float zero must be replaced
        bool sounds {}; // some of it is the App's own sound, not only A under a delay line that still fills
    };
    template<class Clock>
    bool authorizeNative (const NativeWrite& w, Clock clock) noexcept
    {
        if (! w.wrote) return true;
        const EndpointAccess access (endpointBusy);
        if (access.owns && armed() && canRender() && ! pendingTrackReturn()
            && selected.load() && state.load() == State::audioValid && preparedFor (w.format)
            && epoch.load() == w.generation && gain.load() > 0.f // a new match may be published meanwhile: this block kept the old one
            && receiver->authorizeTransientOutput (w.lease, w.capture, clock())
            && selectionRevision.load() == w.revision && armed())
        {
            heardEpoch.store (w.generation, std::memory_order_release);
            if (w.sounds) soundedChoice.store (w.revision, std::memory_order_release);
            return true;
        }
        // Those samples never played. The caller asks silentInstead() what does.
        const bool silent = silentInstead();
        cutRequested.store (silent ? Cut::toSilence : Cut::toDaw, std::memory_order_release);
        playsSilence.store (silent, std::memory_order_release);
        noteOutput (0);
        return false;
    }

    struct Callback
    {
        bool playing, offline, bypassed, hostRecording, otherOutput;
        output_owner::States states;
        bool twoMix = true;
        std::uint64_t formatGeneration = 0;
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

    #include "AppCompareRefSwitch.h"

private:
    // The App itself. false: nothing of the App was written into this block.
    template<class Clock, class BeforeOutput>
    bool renderApp (float* const* out, int channels, int frames, double hostRate,
                    const Clock& clock, Callback callback, BeforeOutput& beforeOutput,
                    std::uint64_t* writtenAudibleEpoch, NativeWrite* native) noexcept
    {
        const auto revision = selectionRevision.load (std::memory_order_acquire);
        if (! callback.twoMix) returnForTrack();
        const float attenuation = gain.load (std::memory_order_acquire);
        const bool audition = canRender() && selected.load (std::memory_order_acquire);
        const auto turn = existingMatch.view (epoch.load (std::memory_order_acquire)); // one look: whether pairs are kept, and for which press
        const bool beside = attenuation > 0.f && ! turn.waiting() && ! turn.measuring(); // nobody waits for this measurement
        const bool collect = wantsMatchInput() && ! mustRestartMatch();
        const bool discard = ! preparedFor (callback.formatGeneration) || (! audition && ! collect) || pendingTrackReturn() || ! allowed (callback)
            || state.load (std::memory_order_acquire) != State::audioValid
            || (! out && frames != 0) || channels < 1 || channels > 2 || frames < 0 || frames > RefBlockReader::maxFrames || hostRate != rate
            || ! std::isfinite (attenuation) || ! (attenuation > 0.0f || (attenuation == -1.0f && matchQueue));
        if (discard || frames == 0)
        {
            // No output witness on a flush, but the filter tail and silence count are continuous.
            if (! discard) return emptyOutput();
            audioReader.drain (*receiver, readClock (clock));
            return noOutput();
        }
        for (int ch = 0; ch < channels; ++ch)
            if (! out[ch]) { audioReader.reset(); return noOutput(); }
        const bool complete = audioReader.assemble (*receiver, frames, channels, readClock (clock));
        // Before any write: the App goes on playing and the DAW's own sound is still measured.
        if (complete && collect && matchQueue && (beside || ! matchViewHidden())
            && wantsMatchInput() && ! mustRestartMatch() && armed()
            && selectionRevision.load (std::memory_order_acquire) == revision
            && validPair (out, frames, channels) && audioReader.current (*receiver, readClock (clock)))
            matchQueue->copy (out, audioReader, frames, channels, static_cast<int> (rate), turn.pairOf(), attenuation < 0.f);
        if (! complete || attenuation < 0.0f || ! audition) return noOutput();
        // No PCM filter state may bridge an underrun; keep the conservative
        // volume envelope and 3s energy while this exact MATCH still owns E.
        const auto renderEpoch = epoch.load (std::memory_order_relaxed); // endpoint gate prevents rearm
        if (monitorEpoch != renderEpoch || monitorRevision != revision || monitorChannels != channels)
        {
            if (appLive) leaveApp(); // the next App fades in after its delay line refills
            const auto heardNow = heardFrames.load (std::memory_order_relaxed);
            if (monitorEpoch == renderEpoch && monitorChannels == channels) monitor.resume (heardNow - monitorAt);
            else monitor.reset();
            monitorEpoch = renderEpoch; monitorRevision = revision; monitorChannels = channels;
            quietFrames = 0;
        }
        else if (monitorInterrupted.load (std::memory_order_relaxed)) { monitor.discontinuePcm(); quietFrames = 0; }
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
        monitorAt = heardFrames.load (std::memory_order_relaxed);
        beforeOutput(); // release the pre-audition observer before touching the buffer
        // Stop retires active first; the later selection/state changes are separate.
        if (! canRender() || pendingTrackReturn() || ! selected.load (std::memory_order_acquire)
            || state.load (std::memory_order_acquire) != State::audioValid
            || selectionRevision.load (std::memory_order_acquire) != revision
            || gain.load (std::memory_order_acquire) <= 0.f
            || ! audioReader.current (*receiver, readClock (clock)) || ! preparedFor (callback.formatGeneration))
        { unsent = frames; audioReader.reset(); return noOutput(); }
        if (native) *native = {true, audioReader.outputLease(), audioReader.oldest(), revision,
                               renderEpoch, callback.formatGeneration, silenced};
        bool wroteAudible = false;
        if (silenced) silence (out, frames, channels); // back after a gap: the App comes up from silence, not over A
        for (int i = 0; i < frames; ++i)
        {
            const double share = monitor.blend (i);
            if (share <= 0) continue; // A, bit for bit, while the delay line fills
            for (int ch = 0; ch < channels; ++ch)
            {
                const auto sample = monitor.output (ch, i);
                out[ch][i] = share >= 1 ? sample : static_cast<float> (out[ch][i] + (sample - static_cast<double> (out[ch][i])) * share);
                if (writtenAudibleEpoch && ! wroteAudible)
                    wroteAudible = sample != 0.f && std::isfinite (sample);
            }
        }
        appLive = true;
        liveShare = monitor.blend (frames - 1);
        silenced = silenced && liveShare < 1;
        if (native) native->sounds = liveShare > 0;
        else if (liveShare > 0) soundedChoice.store (revision, std::memory_order_release); // else authorizeNative
        liveRate = hostRate; liveFormat = callback.formatGeneration; liveChannels = channels;
        if (writtenAudibleEpoch && wroteAudible) *writtenAudibleEpoch = renderEpoch;
        waitingForApp.store (quietFrames >= rate, std::memory_order_release);
        restricted.store (reducing, std::memory_order_release);
        peakFacts.store (monitor.lossFacts().pack(), std::memory_order_relaxed);
        noteOutput (renderEpoch);
        if (! native) heardEpoch.store (renderEpoch, std::memory_order_release); // else authorizeNative
        if (observedRevision.load (std::memory_order_relaxed) != revision)
            observedRevision.store (revision, std::memory_order_release);
        return true;
    }

private:
    template<class Clock> static std::uint64_t readClock (const Clock& clock) noexcept
    {
        if constexpr (std::is_integral_v<Clock>) return static_cast<std::uint64_t> (clock);
        else return clock();
    }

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

    static_assert (std::atomic<float>::is_always_lock_free && std::atomic<double>::is_always_lock_free
                   && std::atomic<bool>::is_always_lock_free && std::atomic<State>::is_always_lock_free
                   && std::atomic<std::uint64_t>::is_always_lock_free);
    void noteOutput (std::uint64_t value) noexcept
    {
        monitorInterrupted.store (value == 0, std::memory_order_relaxed);
        outputEpoch.store (value, std::memory_order_release);
    }
    bool emptyOutput() noexcept { outputEpoch.store (0, std::memory_order_release); return false; }
    bool noOutput() noexcept { noteOutput (0); return false; }
    AppMonitor<RefBlockReader::maxFrames> monitor;
    std::uint64_t monitorEpoch = 0, monitorRevision = 0, monitorAt = 0; // endpointBusy, or quiescent
    int monitorChannels = 0;
    std::atomic<float> matchedEnergy { 0 }, matchDeficit { 0 };
    std::atomic<std::uint64_t> matchDisplayEpoch { 0 }, matchFactRevision { 0 };
    std::atomic<float> matchedReferenceLufs { 0.f }, matchedSourceLufs { 0.f }, matchedGainDb { 0.f };
    std::atomic<bool> capped { false }, restricted { false };
    const std::unique_ptr<Capture> receiver;
    RefBlockReader audioReader;
    std::unique_ptr<PostAppMatchQueue> matchQueue;
    // armQuiescent owns the write, but the message-thread UI reads the epoch
    // without EndpointAccess. The active flag cannot lock a past reader out.
    std::atomic<std::uint64_t> epoch {0}, armedGeneration {0}, heardEpoch {0};
    std::atomic<unsigned> progress { 0 }, tickSignals { 0 };
    unsigned quietFrames = 0;
    std::atomic<bool> waitingForApp { false }, monitorInterrupted { true };
    const void* presentingEditor = nullptr; // editor thread only; never dereferenced
    std::atomic<bool> matchHidden { false };
    std::atomic<bool> dawPresent { false };
    std::atomic<std::uint64_t> appPresent { 0 };
    std::atomic<double> rate { 0.0 }; // the audio thread compares it before it owns the endpoint
    std::atomic<State> state { State::idle };
    std::atomic<std::uint64_t> outputEpoch { 0 }, selectionRevision { 1 }, observedRevision { 0 };
    std::atomic<float> gain { -1.0f };
    std::atomic<bool> endpointBusy { false }, trackReturn { false }, canSwitch { false };
    std::atomic<bool> intent { true }, restart { false }, nextArmOnly { false };
    std::atomic<bool> active { false }, selected { false }, productPrimed { false };
};
}
