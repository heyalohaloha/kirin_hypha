#pragma once
#include "ContentAnalysisProductFixture.h"
#include "CandidateProductHost.h"
#include "CandidateChainHost.h"
#include "../src/HyphaW5LevelPresentation.h"
#include <array>
#include <chrono>
#include <iostream>

namespace w5_linear_product_fixture
{
using content_analysis_product::Clock;
using content_analysis_product::Processor;
using content_analysis_product::require;
constexpr int frames = 512, rate = 48000, declared = 480, changedDelay = 2400, channels = 2;

extern "C" inline std::uint64_t w5FixtureClockNanos() noexcept
{
    return hypha::live_compare::callbackWallNanos();
}

// Flushed at once: when CTest stops the process at its unchanged limit, the captured
// output still names the phase that was running and the real time each earlier phase took.
inline void phaseStarted (const char* name)
{
    static const auto origin = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds> (
        std::chrono::steady_clock::now() - origin).count();
    std::cout << "W5 phase start: " << name << " wall-ms=" << elapsed << std::endl;
}

struct SampleFifo
{
    explicit SampleFifo (int latency) : size (latency) {}
    float exchange (float source, int c) noexcept
    {
        auto& slot = pending[static_cast<std::size_t> (c)][static_cast<std::size_t> (next)];
        const auto previous = slot;
        slot = source;
        if (c + 1 == channels) next = (next + 1) % size;
        return previous;
    }
    int size, next = 0;
    std::array<std::array<float, changedDelay>, channels> pending {};
};

// Synthetic SDK host through normal VST3 adapter, physical FIFO (not project offset
// applied to the input), real JUCE callback, actual Measure/Clock workers and POST UI getter.
// The two installations never share user storage; the caller owns the existing test sandbox.
class Harness
{
public:
    struct PhaseObservation {
        hypha::live_compare::W5PdcStamp pre, post;
        hypha::live_compare::LoopEntryKind kind {};
        std::uint64_t preControl = 0, postControl = 0, accepted = 0;
        bool legacy = false, timing = false;
    };
    const PhaseObservation& observation() const noexcept { return observed; }
    Harness (int actualDelay, float multiplier) : fifo (actualDelay), gain (multiplier)
    {
        api.delay = declared;
        api.removed = true; // ordinary pair, not the optional second PRE used by Candidate fixtures
        preClock.reaper = postClock.reaper = true;
        preClock.reported = postClock.reported = false;
        postClock.content = -declared;
        pre = create (Processor::Role::Pre, preClock);
        post = create (Processor::Role::Post, postClock);
        require (LiveTimingFixtureAccess::timingRingPublished (*pre), "actual PRE timing ring is published");
        ui = post->beginAnalysisUiSession();
        require (ui != 0, "actual LEVEL editor session owns the observation");
    }
    ~Harness()
    {
        if (ui) post->endAnalysisUiSession (ui);
        for (auto* p : { post.get(), pre.get() })
            if (p) { p->getVST3ClientExtensions()->setIHostApplication (nullptr); p->releaseResources(); }
    }

    void step()
    {
        juce::AudioBuffer<float> a (channels, frames), b (channels, frames);
        for (int i = 0; i < frames; ++i)
            for (int c = 0; c < channels; ++c)
            {
                state = state * 1664525u + 1013904223u;
                const auto frame = preClock.content + i;
                const auto varying = static_cast<float> ((state >> 10) / 4194304.0 - 0.5);
                const auto envelope = static_cast<float> (frame % 12789) / 12789.0f;
                a.setSample (c, i, frame < 1500 ? 0.0f : varying * (0.1f + 0.2f * envelope));
            }
        process (*pre, a);
        for (int i = 0; i < frames; ++i)
            for (int c = 0; c < channels; ++c)
                b.setSample (c, i, gain * fifo.exchange (a.getSample (c, i), c));
        process (*post, b);
        // Real hosts issue PRE and POST in the same render turn; never park one
        // role behind the other's asynchronous analysis worker. Resolve both
        // receipts before observing the next turn or the exchange.
        hypha::tests::awaitAnalysisInput (*pre);
        hypha::tests::awaitAnalysisInput (*post);
        preClock.content += frames; postClock.content += frames;
        if (!selected) selected = post->setPairCandidate (pre->instanceId(), {});
        // This is the same service that EditorLiveCompare::refreshLiveCompare calls.
        // A generic processor timer cannot bind the selected PRE's ordinary Watch by itself.
        LiveTimingFixtureAccess::serviceTiming (*post);
        // Inspect the normal synthetic reservation, not a fabricated reader or input hint.
        observed = {};
        hypha::live_compare::W5Admission admission;
        while (LiveTimingFixtureAccess::w5Watch (*post).pop (admission))
        {
            const auto& f = admission.facts;
            observed.pre = f.peerSnapshot.block.w5Pdc; observed.post = f.local.w5Pdc;
            observed.kind = f.timing.kind; observed.timing = f.timing.valid;
            sawLinear = sawLinear || (observed.timing
                && observed.kind == hypha::live_compare::LoopEntryKind::linear
                && observed.pre.valid() && observed.post.valid());
        }
        LiveTimingFixtureAccess::serviceProcessorTimer (*pre);
        LiveTimingFixtureAccess::serviceProcessorTimer (*post);
        time.advanceBlock (frames, rate);
        observed.preControl = LiveTimingFixtureAccess::w5PdcControl (*pre, time.nanos());
        observed.postControl = LiveTimingFixtureAccess::w5PdcControl (*post, time.nanos());
        observed.accepted = LiveTimingFixtureAccess::w5Watch (*post).linearCurrentGeneration.load (std::memory_order_acquire);
        hypha::tests::awaitAnalysisExchange (*pre);
        hypha::tests::awaitAnalysisExchange (*post, true);
    }

    void seekToCurrentProjectPosition()
    {
        // Seek to the same displayed project range (the latest callback's first sample).
        // This ordinary host event arrives before any post-seek PCM.
        pre->kirinHostTimelineReset (true, true);
        post->kirinHostTimelineReset (true, true);
        preClock.content -= frames; postClock.content -= frames;
        fifo = SampleFifo (api.delay);
    }

    void reportNewPdcFromPreOnly (int delay)
    {
        api.delay = delay;
        LiveTimingFixtureAccess::serviceProcessorTimer (*pre);
        // No POST service, no later callback, no fabricated Watch receipt.
        postClock.content = preClock.content - delay;
        fifo = SampleFifo (delay);
    }

    bool point (KirinObservatoryFrame& frame, KirinW5LevelDelta& result)
    {
        if (!post->pollObservatoryFrame (frame)) return false;
        observed.legacy = frame.delta_available != 0;
        if (!post->pollW5LevelDelta (frame, result)) return false;
        require (frame.delta_available == 0, "the normal W5 case is not a result from legacy TIME");
        require (sawLinear, "ordinary REAPER observer is linear with two current PDC witnesses");
        return result.pre_pdc_generation != 0 && result.post_pdc_generation != 0 && (result.mask & 1u) != 0;
    }

    void flushAtAudioEnd()
    {
        auto& lane = LiveTimingFixtureAccess::w5Watch (*post);
        const auto active = lane.linearCurrentGeneration.load (std::memory_order_acquire);
        require (active != 0, "a verified POST window precedes the flush");
        juce::AudioBuffer<float> empty (channels, 0);
        juce::MidiBuffer midi;
        for (auto* processor : { pre.get(), post.get() })
            processor->processBlock (empty, midi);
        require (lane.linearCurrentGeneration.load (std::memory_order_acquire) == active,
                 "a continuous parameter flush cannot withdraw the measured LEVEL window");
    }

    void interruptHost (bool release)
    {
        juce::AudioBuffer<float> audio (channels, frames);
        audio.clear();
        juce::MidiBuffer midi;
        for (auto* processor : { pre.get(), post.get() })
        {
            require (LiveTimingFixtureAccess::w5PdcControl (*processor, time.nanos()) != 0,
                     "interruption fixture requires live PDC evidence");
            if (release) processor->releaseResources();
            else processor->processBlockBypassed (audio, midi);
            require (! LiveTimingFixtureAccess::w5PdcControl (*processor, time.nanos()),
                     "release or direct bypass immediately retires PDC evidence without a timer tick");
            if (processor == pre.get())
            {
                KirinObservatoryFrame current {};
                KirinW5LevelDelta previous {};
                require (! point (current, previous), "interrupting PRE alone withdraws the paired LEVEL window");
            }
        }
        KirinObservatoryFrame frame {};
        KirinW5LevelDelta delta {};
        require (! point (frame, delta), "interrupting the host retires the previous LEVEL difference");
    }

    void expireWithoutAnotherCallback()
    {
        phaseStarted ("expire-without-callback");
        require (LiveTimingFixtureAccess::w5HeartbeatLive (*pre)
                 && LiveTimingFixtureAccess::w5HeartbeatLive (*post), "both active before the fake host stops rendering");
        // 450 ms exceeds the real 400 ms Measure heartbeat; it stays below the
        // independent REAPER PDC mailbox's 500 ms age limit.
        time.advance (std::chrono::milliseconds (450));
        require (!LiveTimingFixtureAccess::w5HeartbeatLive (*pre)
                 && !LiveTimingFixtureAccess::w5HeartbeatLive (*post), "normal 400 ms heartbeat expires on both roles");
        KirinObservatoryFrame frame {};
        KirinW5LevelDelta result {};
        require (!point (frame, result), "a virtual 450 ms callback gap must not expose the old W5 LEVEL Delta");
    }

    bool sawLinearReservation()
    {
        const auto& watch = LiveTimingFixtureAccess::w5Watch (*post);
        return sawLinear && watch.linearCurrentGeneration.load (std::memory_order_acquire) != 0;
    }

private:
    std::unique_ptr<Processor> create (Processor::Role role, Clock& clock)
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        auto p = std::make_unique<Processor> (role);
        auto layout = p->getBusesLayout();
        layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
        layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
        require (p->setBusesLayout (layout), "normal W5 stereo layout");
        p->setPlayHead (&clock);
        hypha::tests::prepareFixtureProcessor (*p, rate, frames);
        require (LiveTimingFixtureAccess::bindW5Clock (*p, w5FixtureClockNanos),
                 "W5's native Measure worker shares the monotonic synthetic host clock before any callbacks");
        require (LiveTimingFixtureAccess::configureReaperClock (*p), "real REAPER VST3 host clock classification");
        p->getVST3ClientExtensions()->setIHostApplication (&api);
        LiveTimingFixtureAccess::enableFixtureWrites (*p);
        return p;
    }

    static void process (Processor& p, juce::AudioBuffer<float>& audio)
    {
        juce::AudioBuffer<float> original;
        original.makeCopyOf (audio);
        juce::MidiBuffer midi;
        p.processBlock (audio, midi);
        for (int c = 0; c < channels; ++c)
            require (std::memcmp (audio.getReadPointer (c), original.getReadPointer (c), frames * sizeof (float)) == 0,
                     "ordinary audio remains bit-identical through the W5 path");
        require (p.getLatencySamples() == 0, "W5 adds no processor latency");
    }

    hypha::tests::CandidateChainHost api;
    hypha::tests::ProductTestClock time;
    Clock preClock, postClock;
    SampleFifo fifo;
    float gain;
    std::uint32_t state = 0x49b2d91au;
    std::unique_ptr<Processor> pre, post;
    std::uint64_t ui = 0;
    bool selected = false, sawLinear = false;
    PhaseObservation observed;
};

inline void w5_reaper_linear_480_gain_delta()
{
    for (const auto gain : { 1.0f, 0.5f })
    {
        Harness host (declared, gain);
        bool proved = false;
        for (int i = 0; i < 360 && !proved; ++i)
        {
            host.step();
            KirinObservatoryFrame frame {};
            KirinW5LevelDelta result {};
            if (!host.point (frame, result)) continue;
            using hypha::observatory::W5LevelPresentation;
            W5LevelPresentation compact, full;
            compact.set (frame, &result, 5.0); full.set (frame, &result, 5.0);
            const auto expected = 20.0 * std::log10 (static_cast<double> (gain));
            for (auto* view : { &compact, &full })
                require (std::abs (view->choose (view->current (frame, 6.0), 0, NAN) - expected) <= 0.03,
                         "real LEVEL compact/full read retains the measured gain difference within 0.03 LU");
            proved = true;
        }
        require (proved, "ordinary REAPER 480 samples must reach the fresh LEVEL display");
        host.flushAtAudioEnd();
        host.interruptHost (gain == 0.5f);
    }
    Harness contradictory (declared + 1, 0.5f);
    bool observedProof = false;
    for (int i = 0; i < 360; ++i)
    {
        contradictory.step();
        observedProof = observedProof || contradictory.sawLinearReservation();
        KirinObservatoryFrame frame {};
        KirinW5LevelDelta result {};
        if (i >= 80)
            require (!contradictory.point (frame, result), "same declared clocks but physical +1 frame must not yield LEVEL Delta");
    }
    require (observedProof, "+1 negative has valid live declared PDC/clock/whole PCM admission");
}

// Both windows have to be populated before reading a revocation: a vacant or timed-out
// fixture must not pass either test by returning an empty reader throughout.
inline KirinW5LevelDelta mature (Harness& host)
{
    KirinW5LevelDelta result {};
    phaseStarted ("initial-windows");
    for (int i = 0; i < 430; ++i)
    {
        KirinObservatoryFrame frame {};
        host.step();
        if (host.point (frame, result) && (result.mask & 3u) == 3u) return result;
    }
    throw std::runtime_error ("fresh 400 ms and 3 s real LEVEL windows did not appear");
}

enum class RecoveryWatchdog { unchanged, refillThenNewWindow };

inline void newWindowsOnly (Harness& host, const char* phase, std::uint32_t expectedPdc,
                            RecoveryWatchdog watchdog = RecoveryWatchdog::unchanged)
{
    constexpr int initialLimit = 430 * frames;
    constexpr int shortWindow = 4 * rate / 10, longWindow = 3 * rate, meterCell = rate / 10;
    constexpr auto refillFrames = static_cast<int> (
        hypha::live_compare::ReaperPdcMailbox::refillNanos * rate / 1'000'000'000u);
    // Existing 1.5 s refill + bounded address coverage + two bracket/timer turns
    // for each role, then one callback for the accepted-receipt readback.
    const auto latestRefillAdmission = refillFrames + static_cast<int> (
        hypha::live_compare::ReaperTimingLimits::scheduling + expectedPdc) + 5 * frames;
    const bool recoveryAfterRefill = watchdog == RecoveryWatchdog::refillThenNewWindow;
    bool shortBeforeLong = false, continuousAdmission = true;
    int limit = initialLimit;
    struct FirstAt {
        int preControl = 0, postControl = 0, prePdc = 0, postPdc = 0, pairedLinear = 0, accepted = 0;
        int newM = 0, newS = 0, lastM = 0, legacy = 0;
        std::uint64_t preGeneration = 0, postGeneration = 0;
    } firstAt;
    const auto first = [] (int& at, bool observed, int frame) { if (!at && observed) at = frame; };
    phaseStarted (phase);
    for (int sample = frames; sample <= limit; sample += frames)
    {
        KirinObservatoryFrame frame {};
        KirinW5LevelDelta data {};
        host.step();
        const bool shortReady = host.point (frame, data);
        const auto& o = host.observation();
        first (firstAt.preControl, o.preControl != 0, sample);
        first (firstAt.postControl, o.postControl != 0, sample);
        first (firstAt.prePdc, o.pre.valid() && o.pre.delay == expectedPdc, sample);
        first (firstAt.postPdc, o.post.valid() && o.post.delay == expectedPdc, sample);
        const bool paired = o.pre.valid() && o.post.valid() && o.pre.delay == expectedPdc && o.post.delay == expectedPdc
            && o.timing && o.kind == hypha::live_compare::LoopEntryKind::linear;
        first (firstAt.pairedLinear, paired, sample);
        if (paired && !firstAt.accepted && o.accepted && o.accepted == o.post.generation)
        {
            firstAt.accepted = sample;
            firstAt.preGeneration = o.pre.generation; firstAt.postGeneration = o.post.generation;
        }
        if (firstAt.accepted && (!paired || o.accepted != firstAt.postGeneration
            || o.pre.generation != firstAt.preGeneration || o.post.generation != firstAt.postGeneration))
            continuousAdmission = false;
        first (firstAt.newM, shortReady, sample);
        first (firstAt.newS, (data.mask & 2u) != 0, sample);
        first (firstAt.legacy, o.legacy, sample);
        if (shortReady) firstAt.lastM = sample;
        if (sample < shortWindow)
            require (!shortReady, "no old M before 400 ms of new proof");
        if (recoveryAfterRefill && shortReady)
            require (firstAt.accepted && sample + frames - firstAt.accepted >= shortWindow,
                     "refill cannot shorten M from first accepted callback");
        if ((data.mask & 2u) != 0)
        {
            require (sample >= longWindow, "no previous S before 3 s of new proof");
            require (shortReady && shortBeforeLong, "fresh M precedes the fresh S");
            if (recoveryAfterRefill)
            {
                require (firstAt.accepted && continuousAdmission && sample + frames - firstAt.accepted >= longWindow,
                         "S after refill needs three seconds in the same newly admitted generation");
                std::cout << "W5 PDC refill: phase=" << phase << " accepted=" << firstAt.accepted
                          << " first-M=" << firstAt.newM << " first-S=" << sample << " bound=" << limit << '\n';
            }
            return;
        }
        shortBeforeLong = shortBeforeLong || shortReady;

        // The original pre-proof/hang bound and the non-refill cases remain unchanged.
        // Only an already recovered M with continuous, timely current admission can wait
        // for the genuine three seconds of that proof; one 100 ms grid step aligns output.
        if (recoveryAfterRefill && sample == initialLimit && shortReady && continuousAdmission
            && firstAt.accepted && firstAt.accepted <= latestRefillAdmission
            && sample + frames - firstAt.accepted < longWindow)
            limit = firstAt.accepted + longWindow + meterCell + frames;
    }
    std::cerr << "W5 PDC diagnostic: phase=" << phase << " expected-delay=" << expectedPdc
              << " frame-by=" << limit
              << " pre-control=" << firstAt.preControl << " post-control=" << firstAt.postControl
              << " pre-stamp=" << firstAt.prePdc << " post-stamp=" << firstAt.postPdc
              << " paired-linear=" << firstAt.pairedLinear << " accepted=" << firstAt.accepted
              << " pre-gen=" << firstAt.preGeneration << " post-gen=" << firstAt.postGeneration
              << " first-M=" << firstAt.newM << " last-M=" << firstAt.lastM
              << " first-S=" << firstAt.newS << " legacy=" << firstAt.legacy << '\n';
    throw std::runtime_error (std::string (phase) + ": new current M and S did not independently recover");
}

inline void w5_reaper_linear_seek_drops_window()
{
    Harness host (declared, 0.5f);
    const auto before = mature (host);
    phaseStarted ("seek-retires-old-value");
    host.seekToCurrentProjectPosition();
    KirinObservatoryFrame frame {};
    KirinW5LevelDelta now {};
    require (!host.point (frame, now) && before.mask, "same-position seek retires the old UI value immediately");
    newWindowsOnly (host, "seek", declared);
}

inline void w5_reaper_linear_pdc_change_drops_window()
{
    Harness host (declared, 0.5f);
    const auto before = mature (host);
    phaseStarted ("pdc-increase-retires-old-value");
    host.reportNewPdcFromPreOnly (changedDelay);
    KirinObservatoryFrame frame {};
    KirinW5LevelDelta now {};
    require (!host.point (frame, now) && before.mask, "PRE-only PDC observation retires old W5 before POST callbacks");
    newWindowsOnly (host, "increase-480-to-2400", changedDelay);
    now = {};
    phaseStarted ("pdc-decrease-retires-old-value");
    host.reportNewPdcFromPreOnly (declared);
    require (!host.point (frame, now), "decline/refill never borrows the old settled LISTEN token for W5");
    newWindowsOnly (host, "decrease-2400-to-480", declared, RecoveryWatchdog::refillThenNewWindow);
    host.expireWithoutAnotherCallback();
}
}
