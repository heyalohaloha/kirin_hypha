#pragma once
#include "PassiveObservation.h"
#include "ProductWaitCause.h"
#include "ProductContinuedList.h"
#include "ProductAdmissionDiag.h"
#include "ProductAutoListHold.h"
#include "ProductCurrentItem.h"
#include "ProductStoppedCadenceRegistryV2.h"
#include "ConfirmedDeviceBuffer.h"
#include "OwnPluginClocks.h"
#include <algorithm>
#include <array>
#include <limits>
#include "AdmissionDiagnosticTransition.h"
#include <utility>
#include "../HyphaSignalNativeCallback.h"
#include "../live_compare/CallbackWallClock.h"
namespace hypha::signal_product
{
// The published lease holds a module reference until retirement on this
// module's control thread. No ffi owner or processor address is exchanged.
// An optional, versioned finishing observer. It cannot arm a trial or
// read PCM. Absence only makes timing unavailable; v1 remains unchanged.
using FinishPre = void (*) (const EndpointLease*, const NativeBlockFacts*, std::uint32_t) noexcept;
struct LastPre { EndpointLease lease; NativeBlockFacts facts; };
struct Module
{
    FinishPre finish {};
    StoppedCadenceExchangeV2 stoppedCadence {};
    confirmed_buffer::Exchange confirmedBuffer {}; // optional; absent means no confirmation
    OwnPluginClocksRead ownClocks {}; // optional; absent means one shared count
    void* handle {};
    const SignalBridgeV1* api {};
    ~Module();
    static std::shared_ptr<Module> findLoaded();
};
// PRE only: the POST loaded beside us speaks another bridge version, so it cannot hear of us.
bool peerBridgeMismatch() noexcept;
struct Publication
{
    std::shared_ptr<Module> module;
    EndpointLease lease;
};
class ProductEndpoint final
{
    using Native = signal_measure::NativeCallback;
    static_assert (std::atomic<bool>::is_always_lock_free && std::atomic<Word>::is_always_lock_free,
                   "Native RT bypass fence must use native lock-free atomics");
    std::shared_ptr<Module> module;
    Word cadenceToken {}, cadenceModuleAttempt {}, confirmedModuleAttempt {};
    local_blind::RtPublicationSlot<Publication> active, monitor;
    EndpointIdentity registered {};
    RunSpec requested {};
    Word serial {};
    EndpointLease stopLease {}; // message-thread-only, never grants Start
    // What reaches the speakers is muted; and whether a published command does that.
    std::atomic<bool> output {}, commandOutput {}, nextPressTransfer {};
    std::atomic<bool> returning {}; // the 20 ms rise is not over; for the notice only
    signal_measure::PostReturnFade returnFade; // this endpoint owns the *final* PCM
    template <typename Sample>
    bool finishOutput (juce::AudioBuffer<Sample>& pcm, bool cleared, std::uint32_t rate) noexcept
    {
        if (cleared) { returnFade.muted(); pcm.clear(); }
        else if (! returnFade.pass (pcm, rate)) cleared = true;
        output.store (cleared);
        returning.store (returnFade.active());
        return cleared;
    }
    // Of the original input, before anything clears the same buffer. Not a number if there is
    // none: that is never taken for a quiet input.
    template <typename Sample>
    static float inputPeak (const juce::AudioBuffer<Sample>& pcm) noexcept
    {
        if (pcm.getNumChannels() < 1 || pcm.getNumSamples() <= 0)
            return std::numeric_limits<float>::quiet_NaN();
        float peak = 0;
        for (int i = 0; i < pcm.getNumChannels(); ++i)
            for (int n = 0; n < pcm.getNumSamples(); ++n)
            {
                const auto sample = static_cast<float> (std::abs (pcm.getReadPointer (i)[n]));
                peak = std::isfinite (sample) ? std::max (peak, sample) : std::numeric_limits<float>::max();
            }
        return peak;
    }
    // One POST callback of the hold below: whether this block must be cleared too.
    bool holdOutput (std::uint32_t result, const EndpointLease& l, Word now, std::uint8_t transport,
                     std::uint32_t rate, std::uint32_t frames, float peak) noexcept
    {
        const bool cleared = (result & muted) != 0;
        commandOutput.store (cleared);
        const auto kept = kirin_hypha_post_hold_block (hold.get(), now, transport == 2, rate, frames, peak, returnFade.active(),
                                                       cleared, result & releaseWordBits, l.action, l.run);
        if (kept == 2) returnFade.muted(); // this POST replaced one that was still rising
        return cleared || kept == 1;
    }
    // Outlives every trial: keeps the speakers muted after a command released.
    const std::unique_ptr<KirinPostHold, void (*) (KirinPostHold*)> hold {
        kirin_hypha_post_hold_create (live_compare::callbackWallNanos()),
        [] (KirinPostHold* h) { kirin_hypha_post_hold_destroy (h, live_compare::callbackWallNanos()); } };
    bool countsApart {}; // message thread: this DAW is known to count for every plug-in, for good
    std::atomic<bool> separateClocks {}; // that, or the loaded POST module's answer, never kept beyond it
    std::atomic<Word> invalidation {}, hostEvidenceAt {}, lastReleaseCallbackAt {};
    // Counts only the native releases among the invalidations: those always start over.
    std::atomic<Word> nativeReleases {};
    Word lastNativeReleases {};
    InFlightRun inFlight; // audio callback only
    Word lastInvalidation {};
    AdmissionDiagnosticTransition admissionObservations, clockObservations;
    bool acceptedFileStop {}; // POST message thread; not a transport command
    bool stoppedByUser {}; // message thread: the last run ended by the user's Stop
    Word choiceBound {}; // identity of the confirmed buffer this registration stands on
    Word currentChoice (std::uint32_t& frames) noexcept
    {
        confirmed_buffer::Request none {};
        Word identity {};
        frames = module && module->confirmedBuffer
            ? module->confirmedBuffer (confirmed_buffer::opPeek, &none, &identity, sizeof (none))
            : confirmed_buffer::unreadable;
        return identity;
    }
    void forgetEndpoint() noexcept;
    void noteReregister (const EndpointIdentity&, Word invalidations, bool newRequest, bool transfer, bool kept) const noexcept;
    // Only POST reads the book. PRE's withdrawals arrive as "PRE side" in the registry;
    // POST's own reason for the same run is more exact and replaces it.
    static void noteEnd (Word action, wait_cause::Cause cause) noexcept
    {
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        wait_cause::endBook.note (action, cause);
        wait_cause::endBook.refinePreSide (action, cause);
       #else
        juce::ignoreUnused (action, cause);
       #endif
    }
    wait_cause::Cause unstableCause() const noexcept
    {
        using State = PassiveObservation::ReadState;
        switch (passiveBlocks.lastReason())
        {
            case State::playing: return wait_cause::Cause::passivePlaying;
            case State::offlineRender: return wait_cause::Cause::passiveOffline;
            case State::recordingOrBypass: return wait_cause::Cause::passiveRecordOrBypass;
            case State::format: case State::formatTransition: case State::variableVstQuantum:
                return wait_cause::Cause::passiveShape;
            default: return wait_cause::Cause::passiveUnstable;
        }
    }
    bool status (Status&, std::uint32_t = inspect, Word = 0, Word = 0) noexcept;
public:
    AdmissionDiagnosticTransition& admissionDiagnostic() noexcept { return admissionObservations; }
    AdmissionDiagnosticTransition& stoppedClockDiagnostic() noexcept { return clockObservations; }
    PassiveObservation passiveBlocks;
    // Audio thread: a stopped VST3 count of this process belongs to one plug-in only.
    bool ownPluginClock() const noexcept { return separateClocks.load (std::memory_order_relaxed); }
    ~ProductEndpoint();
    void service (const EndpointIdentity&, const RunSpec*);
    // A replaced or withdrawn confirmation is a change, never "unreadable": the
    // pair built on the old one ends now. A busy book is only unreadable.
    bool withdrawReplacedChoice() noexcept
    {
        if (! choiceBound) return false;
        std::uint32_t frames {};
        const auto identity = currentChoice (frames);
        if (frames == confirmed_buffer::unreadable || identity == choiceBound) return false;
        choiceBound = 0;
        invalidateForNativeRelease (wait_cause::Cause::hostChanged);
        return true;
    }
    // A tick that could not read: reclaim only. Evidence keeps ageing.
    void keepThroughUnreadable()
    {
        withdrawReplacedChoice();
        if (module) module->api->collectRetired();
        admission_diag::appendWaitCauses();
    }
    std::optional<CadenceDiscoveryV2> observeStoppedCadence (const CadenceDiscoveryV2&,Word);
    void clearStoppedCadence() noexcept;
    // Message thread. The user's device-buffer confirmation in the POST module.
    std::uint32_t confirmedBuffer (unsigned op, const confirmed_buffer::Request&, Word& identity) noexcept;
    void observedHostAt (Word when) noexcept { hostEvidenceAt.store (when); }
    bool standsButForName (const EndpointIdentity& now) const noexcept { return serial && sameButName (registered, now); }
    // Not after a new preparation, a restored song or another choice: the name may be a new one by now.
    bool registeredName (EndpointIdentity& now) const noexcept
    { return serial && nativeReleases.load() == lastNativeReleases && takeName (registered, now); }
    // Without a name to go on with, only an endpoint that is not the master may wait for its own.
    bool mayAwaitName (const HostEvidence& now) const noexcept
    { return ! serial || (registered.route != 2 && registered.host.prepare == now.prepare); }
    bool standsUntilSteady (const HostEvidence& now) const noexcept { return serial && sameUntilSteady (registered, now); }
    void collect() noexcept { active.collect(); monitor.collect(); }
    bool needsService() const noexcept { return hasPrepared() || passiveBlocks.supportedFormat(); }
    bool hasPrepared() const noexcept { return active.hasPublishedRealtime(); }
    bool ownsPostOutput() const noexcept { return output.load(); }
    // Back at its full level: only then may the notice say so.
    bool postOutputReturned() const noexcept { return ! output.load() && ! returning.load(); }
    // A take is measuring here: its Stop comes before the return of the output.
    bool stopComesFirst() noexcept
    {
        Status s {};
        return inspectCurrent (s) && s.started && ! s.revoked && ! s.tail;
    }
    // Muted with no take in progress: the user may return POST with one press.
    bool awaitsUserRelease() noexcept
    {
        Status s {};
        return ownsPostOutput() && ! mutedWithoutProcessing()
            && (! inspectCurrent (s) || s.tail || s.revoked || ! s.started);
    }
    // A Start click during an already revoked mute may hand the old
    // protection to the same POST; never grant the next run from that click.
    bool requestNextAfterHeld() noexcept
    {
        Status s {};
        if (! registered.post || ! ownsPostOutput() || ! status (s) || ! s.revoked) return false;
        nextPressTransfer.store (true, std::memory_order_release);
        return true;
    }
    // Only when 4 s of playing opens all that mutes here, not one of several.
    bool endsOnPlay() const noexcept
    {
        return (kirin_hypha_post_hold_inherited (hold.get()) & 32u) != 0;
    }
    // The one press that returns the output, from the notice and from MENU.
    bool releaseOutput() noexcept;
    // POST is still muted and nothing can progress until the DAW calls again.
    bool mutedWithoutProcessing() const noexcept
    {
        const auto now = live_compare::callbackWallNanos();
        const auto last = lastReleaseCallbackAt.load (std::memory_order_relaxed);
        const bool releaseCallback = last && now >= last && now - last < 1000000000;
        return ownsPostOutput() && ! releaseCallback && passiveBlocks.silent (now);
    }
    void invalidateForNativeRelease (wait_cause::Cause cause) noexcept
    {
        hostEvidenceAt.store (0);
        nativeReleases.fetch_add (1); // before the invalidation the message thread looks for
        invalidation.fetch_add (1);
        active.withRealtime ([cause] (Publication& p) {
            noteEnd (p.lease.action, cause);
            p.module->api->revoke (&p.lease);
        });
    }
    void rememberFileStop() noexcept { acceptedFileStop = true; }
    bool takeFileStop() noexcept { return std::exchange (acceptedFileStop, false); }
    Word fileSerial() const noexcept { return registered.post ? serial : 0; }
    bool takeResult (NativeResult& out) noexcept
    {
        return registered.post && serial && module && module->api->readResult (serial, &out, sizeof (out))
            && out.plan == requested.plan && out.generation == requested.pair && out.receipt && out.run;
    }
    bool currentAutoItem (CurrentPostItem& out) noexcept;
    bool inspectCurrent (Status& state) noexcept { return registered.post && status (state); }
    Word currentUserGeneration() noexcept;
    Word currentActionGeneration() noexcept
    {
        withdrawReplacedChoice();
        if (! registered.post || invalidation.load() != lastInvalidation) return 0;
        const auto p = active.borrowControl();
        return p && p->lease.serial == serial ? p->lease.action : 0;
    }
    // The one series of takes a Stop belongs to (ProductPair action). It stays
    // the same across automatic takes. A new offer has another.
    Word currentUserActionId() noexcept
    {
        if (! registered.post) return 0;
        const auto p = active.borrowControl();
        return p ? p->lease.action : stopLease.action;
    }
    // Message thread only. No stale paired command may be used after
    // a mode/plan edit while a fresh control snapshot is still pending.
    bool matchesRequest (bool automatic, Word revision) noexcept
    {
        withdrawReplacedChoice();
        return registered.post && serial && requested.plan && requested.pair && revision
            && requested.revision == revision && requested.automatic == (automatic ? 1 : 0)
            && invalidation.load() == lastInvalidation;
    }
    // The pair a start was prepared for is still the chosen one. Our own watch can let a PRE go by itself.
    bool preparedFor (Word pair, const char* preId) const noexcept
    { return requested.pair != 0 && requested.pair == pair && std::strcmp (requested.preId, preId) == 0; }
    bool controlReady() noexcept;
    Native::PreReadout preReadout (Word) noexcept;
    bool stopFromPre (Word generation) noexcept;
    bool userAction (Native::UserAction, Word sequence) noexcept;
    template <typename Sample>
    bool withoutUsableNativePath (juce::AudioBuffer<Sample>& pcm, bool post, wait_cause::Cause cause,
                                  std::uint32_t rate = 0, std::uint8_t transport = 0, Word now = 0) noexcept
    {
        invalidateForNativeRelease (cause);
        if (! post) return false;
        if (cause == wait_cause::Cause::offlineRender) return false;
        // A callback without a sample or a channel has no output: nothing ends or returns there.
        const auto frames = pcm.getNumChannels() < 1 ? 0u : static_cast<std::uint32_t> (std::max (0, pcm.getNumSamples()));
        NativeBlockFacts f {};
        f.tick = now ? now : live_compare::callbackWallNanos();
        f.frames = frames; f.rate = rate; f.transport = transport;
        // This is only a release-button heartbeat, never measurement readiness.
        if (frames) lastReleaseCallbackAt.store (f.tick, std::memory_order_relaxed);
        // Existing bridge entry with an explicitly unusable shape. No input
        // pointers are forwarded and it cannot generate or capture a sample.
        f.channels = 0; f.precision = sizeof (Sample) * 8;
        std::uint32_t result = passive;
        EndpointLease lease {};
        active.withRealtime ([&] (Publication& p) {
            lease = p.lease;
            f.released = kirin_hypha_post_hold_starts_block (hold.get(), f.tick, transport == 2, frames, lease.action, lease.run);
            if constexpr (std::is_same_v<Sample, double>)
                result = p.module->api->process64 (&p.lease, &f, nullptr, nullptr);
            else
                result = p.module->api->process32 (&p.lease, &f, nullptr, nullptr);
        });
        if (frames == 0) return ownsPostOutput(); // what was muted is still muted
        const bool cleared = holdOutput (result, lease, f.tick, transport, rate, frames, inputPeak (pcm));
        const bool fading = returnFade.active();
        return finishOutput (pcm, cleared, rate) || fading;
    }
    void finishPre (const LastPre& tail) noexcept
    {
        if (! tail.lease.serial) return;
        active.withRealtime ([&] (Publication& p) {
            if (tail.lease.serial == p.lease.serial && tail.lease.slot == p.lease.slot
                && tail.lease.run == p.lease.run && tail.lease.action == p.lease.action && p.module->finish)
                p.module->finish (&tail.lease, &tail.facts, sizeof (tail.facts));
        });
    }
    template <typename Sample>
    signal_measure::BlockOutcome process (juce::AudioBuffer<Sample>& pcm, const HostProcessClock& clock,
        Word now, Word prepare, std::uint32_t rate, std::uint8_t wrapper, bool post, int channels,
        std::uint8_t transport, bool offline, bool bypass, bool reserved, bool recording, LastPre* tail = nullptr) noexcept
    {
        const int frames = pcm.getNumSamples();
        if (channels < 1 || channels > 2 || pcm.getNumChannels() != channels || frames < 1 || frames > 4096)
        {
            const auto isolated = withoutUsableNativePath (pcm, post, wait_cause::Cause::blockShape, rate, transport, now);
            return { isolated, post && ownsPostOutput(), 0 };
        }
        NativeBlockFacts f {};
        f.tick = now; f.prepare = prepare;
        f.position = clock.positionSamples;
        f.render = clock.auxiliary.samples;
        f.frames = static_cast<std::uint32_t> (frames);
        f.rate = rate; f.channels = static_cast<std::uint8_t> (channels);
        f.wrapper = wrapper; f.precision = sizeof (Sample) * 8;
        f.transport = transport; f.recording = transport ? (recording ? 2 : 1) : 0;
        f.offline = offline; f.bypass = bypass; f.busy = reserved;
        f.positionValid = clock.hasPosition && clock.clockSource == KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
        f.source = clock.auxiliary.valid ? static_cast<std::uint8_t> (clock.auxiliary.source) : 0;
        // The pair-only tag must never arrive as an auxiliary host clock.
        if (clock.auxiliary.valid && (! f.source || f.source > 3))
            f.source = 255;
        if (! clock.auxiliary.valid && wrapper == 2
            && (clock.playing || (clock.auxiliary.source != AuxiliaryClockSource::unavailable
                                  && clock.auxiliary.source != AuxiliaryClockSource::vst3Continuous)))
            f.source = 255;
        // An Audio Unit without sample time is only known where the plug-ins count apart.
        if (! clock.auxiliary.valid && wrapper == 1 && ! ownPluginClock()) f.source = 255;
        const auto mode = clock.vst3BlockTiming.processMode;
        f.processing = static_cast<std::uint8_t> (mode >= 0 && mode <= 2 ? mode + 1 : 0);
        const bool stable = passiveBlocks.observeNativeBlock (f, clock.vst3BlockTiming);
        if (! stable && hostEvidenceAt.exchange (0)) invalidation.fetch_add (1);
        // Only instance-local input, before any mute, write or audition.
        // No retained PCM or IO, even when the instance is not measuring.
        monitor.withRealtime ([&] (Publication& m) {
            bool heard = false, broken = false; // sound beside a broken sample is still sound
            for (int i = 0; i < channels; ++i)
            {
                const auto* data = pcm.getReadPointer (i);
                for (int n = 0; n < frames; ++n)
                    if (! std::isfinite (data[n])) broken = true;
                    else if (std::abs (data[n]) >= 1.0e-7) heard = true;
            }
            const auto input = heard ? WitnessObservation::heard
                             : broken ? WitnessObservation::invalid : WitnessObservation::quiet;
            m.module->api->observeInput (m.lease.serial, m.lease.slot, &f, static_cast<std::uint8_t> (input));
        });
        const float peak = post ? inputPeak (pcm) : 0;
        std::uint32_t result = passive;
        EndpointLease lease {};
        active.withRealtime ([&] (Publication& p) {
            lease = p.lease;
            if (post) f.released = kirin_hypha_post_hold_starts_block (hold.get(), now, transport == 2, f.frames, lease.action, lease.run);
            const auto evidence = hostEvidenceAt.load();
            const bool late = ! post && ! inFlight.sounding (p.lease.run) && evidenceExpired (now, evidence);
            if (! stable || evidenceExpired (now, evidence, inFlight.grace (p.lease.run)))
            {
                wait_cause::endpointLatch.note (! stable ? wait_cause::Cause::passiveUnstable
                    : ! evidence ? wait_cause::Cause::hostChanged : wait_cause::Cause::evidenceStale,
                    wait_cause::ageMs (now, evidence));
                noteEnd (p.lease.action, ! stable ? unstableCause()
                    : ! evidence ? wait_cause::Cause::hostChanged : wait_cause::Cause::evidenceStale);
                p.module->api->revoke (&p.lease);
            }
            auto* a = pcm.getWritePointer (0);
            auto* b = channels == 2 ? pcm.getWritePointer (1) : nullptr;
            if constexpr (std::is_same_v<Sample, double>)
                result = p.module->api->process64 (&p.lease, &f, a, b);
            else
                result = p.module->api->process32 (&p.lease, &f, a, b);
            if (late && (result & isolated) != 0)
            {
                // The first test signal of a take, on evidence too old to start with: it never leaves PRE.
                pcm.clear();
                wait_cause::endpointLatch.note (wait_cause::Cause::evidenceStale, wait_cause::ageMs (now, evidence));
                p.module->api->revoke (&p.lease);
                result |= revoked;
            }
            inFlight.rendered (p.lease.run, (result & (isolated | muted)) != 0);
            if (! post && tail && p.module->finish && result == isolated)
                *tail = { p.lease, f };
        });
        bool cleared = post && holdOutput (result, lease, now, transport, rate, f.frames, peak);
        const bool fading = post && returnFade.active();
        if (post) cleared = finishOutput (pcm, cleared, rate);
        return { cleared || fading || (result & isolated) != 0, cleared, 0 };
    }
};
}
