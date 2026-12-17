#pragma once
#include "PassiveObservation.h"
#include <array>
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
    void* handle {};
    const SignalBridgeV1* api {};
    ~Module();
    static std::shared_ptr<Module> findLoaded();
};
struct Publication
{
    std::shared_ptr<Module> module;
    EndpointLease lease;
};
class ProductEndpoint final
{
    using Native = signal_measure::NativeCallback;
    std::shared_ptr<Module> module;
    local_blind::RtPublicationSlot<Publication> active, monitor;
    EndpointIdentity registered {};
    RunSpec requested {};
    Word serial {};
    EndpointLease stopLease {}; // message-thread-only, never grants Start
    std::atomic<bool> output {};
    std::atomic<Word> invalidation {}, hostEvidenceAt {};
    Word lastInvalidation {};
    std::array<Word, 6> lastAdmissionAttempt {};
    bool loggedAdmissionAttempt {};
    bool acceptedFileStop {}; // POST message thread; not a transport command
    void forgetEndpoint() noexcept;
    bool status (Status&, std::uint32_t = inspect, Word = 0, Word = 0) noexcept;
public:
    bool firstAdmissionDiagnostic (std::array<Word, 6> key, bool rejected) noexcept
    {
        if (! rejected) { loggedAdmissionAttempt = false; return false; }
        if (loggedAdmissionAttempt && lastAdmissionAttempt == key) return false;
        lastAdmissionAttempt = key;
        return loggedAdmissionAttempt = true;
    }
    PassiveObservation passiveBlocks;
    ~ProductEndpoint();
    void service (const EndpointIdentity&, const RunSpec*);
    void observedHostAt (Word when) noexcept { hostEvidenceAt.store (when); }
    void collect() noexcept { active.collect(); monitor.collect(); }
    bool needsService() const noexcept { return hasPrepared() || passiveBlocks.supportedFormat(); }
    bool hasPrepared() const noexcept { return active.hasPublishedRealtime(); }
    bool ownsPostOutput() const noexcept { return output.load(); }
    void invalidateForNativeRelease() noexcept
    {
        hostEvidenceAt.store (0);
        invalidation.fetch_add (1);
        active.withRealtime ([] (Publication& p) { p.module->api->revoke (&p.lease); });
    }
    void rememberFileStop() noexcept { acceptedFileStop = true; }
    bool takeFileStop() noexcept { return std::exchange (acceptedFileStop, false); }
    Word fileSerial() const noexcept { return registered.post ? serial : 0; }
    bool takeResult (NativeResult& out) noexcept
    {
        return registered.post && serial && module && module->api->readResult (serial, &out, sizeof (out))
            && out.plan == requested.plan && out.generation == requested.pair && out.receipt && out.run;
    }
    bool inspectCurrent (Status& state) noexcept { return registered.post && status (state); }
    Word currentUserGeneration() noexcept;
    // Message thread only. No stale paired command may be used after
    // a mode/plan edit while a fresh control snapshot is still pending.
    bool matchesRequest (bool automatic, Word revision) const noexcept
    {
        return registered.post && serial && requested.plan && requested.pair && revision
            && requested.revision == revision && requested.automatic == (automatic ? 1 : 0)
            && invalidation.load() == lastInvalidation;
    }
    bool controlReady() noexcept;
    Native::PreReadout preReadout (Word) noexcept;
    void stopFromPre (Word generation) noexcept;
    bool userAction (Native::UserAction, Word sequence) noexcept;
    template <typename Sample>
    bool withoutUsableNativePath (juce::AudioBuffer<Sample>& pcm, bool post) noexcept
    {
        invalidateForNativeRelease();
        if (! post || ! ownsPostOutput()) return false;
        pcm.clear();
        return true;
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
            const auto cleared = withoutUsableNativePath (pcm, post);
            return { cleared, cleared, 0 };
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
        const bool stable = passiveBlocks.observeNativeBlock (f, clock.vst3BlockTiming);
        if (! stable && hostEvidenceAt.exchange (0)) invalidation.fetch_add (1);
        // Only instance-local input, before any mute, write or audition.
        // No retained PCM or IO, even when the instance is not measuring.
        monitor.withRealtime ([&] (Publication& m) {
            auto input = WitnessObservation::quiet;
            for (int i = 0; i < channels; ++i)
            {
                const auto* data = pcm.getReadPointer (i);
                for (int n = 0; n < frames; ++n)
                {
                    if (! std::isfinite (data[n])) { input = WitnessObservation::invalid; break; }
                    if (std::abs (data[n]) >= 1.0e-7) input = WitnessObservation::heard;
                }
                if (input == WitnessObservation::invalid) break;
            }
            m.module->api->observeInput (m.lease.serial, m.lease.slot, &f, static_cast<std::uint8_t> (input));
        });
        std::uint32_t result = passive;
        active.withRealtime ([&] (Publication& p) {
            const auto evidence = hostEvidenceAt.load();
            if (! stable || ! evidence || (now >= evidence && now - evidence >= 500000000))
                p.module->api->revoke (&p.lease);
            auto* a = pcm.getWritePointer (0);
            auto* b = channels == 2 ? pcm.getWritePointer (1) : nullptr;
            if constexpr (std::is_same_v<Sample, double>)
                result = p.module->api->process64 (&p.lease, &f, a, b);
            else
                result = p.module->api->process32 (&p.lease, &f, a, b);
            if (! post && tail && p.module->finish && result == isolated)
                *tail = { p.lease, f };
        });
        const bool cleared = post && (result & muted);
        if (cleared) pcm.clear();
        output.store (cleared);
        return { cleared || (result & isolated) != 0, cleared, 0 };
    }
};
}
