#pragma once
#include "../src/PluginProcessor.h"
#include "../src/HyphaLiveCompareClockPolicy.h"

#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
extern "C" bool kirin_hypha_test_start_record (KirinHypha*);
extern "C" bool kirin_hypha_test_record_ready (KirinHypha*);
extern "C" std::uint64_t kirin_hypha_test_oversized_drops (KirinHypha*);
extern "C" std::uint32_t kirin_hypha_test_heartbeat (KirinHypha*);
extern "C" bool kirin_hypha_test_analysis_input_drained (KirinHypha*);
extern "C" bool kirin_hypha_test_wait_analysis_input (KirinHypha*, std::uint32_t);
extern "C" bool kirin_hypha_test_wait_analysis_exchange (KirinHypha*, std::uint32_t, bool);
extern "C" bool kirin_hypha_test_bind_w5_clock (KirinHypha*, std::uint64_t (*)());
extern "C" bool kirin_hypha_test_w5_heartbeat_live (KirinHypha*);
#endif

// Non-shipping synthetic host. Both compilers must model the SAME measured clock policy;
// opt-in macOS tracing must not secretly supply a prerequisite missing from the Windows test.
// There is no exported hook, new product field, or run-time certificate bypass. Configuration
// happens before callbacks; reads below are bounded atomics on the fixture's owning thread.
class LiveTimingFixtureAccess
{
public:
   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
   #if ! defined (KIRIN_HYPHA_U07Q)

    static float exchangePinPostTarget (KirinHyphaProcessorBase& p, float target)
    {
        return p.liveCompare.postTarget.exchange (target);
    }
    static void service (KirinHyphaProcessorBase& p) { p.timerCallback(); }
    static std::uint64_t resultFormat (const KirinHyphaProcessorBase& p) { return p.liveCompare.resultFormat.number.load(); }
    static int canonicalMeasurementState (const KirinHyphaProcessorBase& p)
    {
        const juce::ScopedLock lock (p.handleLock);
        return p.hyphaHandle ? kirin_hypha_get_signal_state (p.hyphaHandle) : -1;
    }
    static bool explicitVst3BypassBadge (const KirinHyphaProcessorBase& p)
    { return p.vst3ParameterBypassed(); }
    static const char* signalObstruction (KirinHyphaProcessorBase& p)
    {
        hypha::signal_product::EndpointIdentity endpoint {};
        hypha::signal_product::RunSpec request {};
        bool noise = false, geometry = false;
        const char* reason = "";
        p.observeProductSignal (endpoint, request, noise, geometry, reason);
        return reason;
    }
    static void showAutoList (KirinHyphaProcessorBase& p, const hypha::measure_face::AutoSnapshot& list,
                              const hypha::measure_face::SignalSnapshot& signal)
    {
        p.productSnapshot.automatic = list; p.productSnapshot.signal = signal;
        p.productPlan = signal.selection;
        p.liveCompare.authority.revoke(); // what choosing a PRE does: a pair has a ticket
        p.autoResultStartContext = p.currentAutoResultContext(); p.autoResultViewRevision = 0;
        p.productSnapshot.automatic.revision = ++p.productSnapshotRevision;
    }
    static void endAutoList (KirinHyphaProcessorBase& p)
    { p.productSnapshot.automatic = {}; p.autoResultStartContext = {}; p.autoResultViewRevision = 0; }
    static bool stoppedEvidence (KirinHyphaProcessorBase& p)
    {
        hypha::signal_product::HostEvidence host {};
        return p.signalMeasureCallback.passiveBlocks.read (host, hypha::live_compare::callbackWallNanos());
    }
   #endif
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY && (defined (__APPLE__) || defined (_WIN32))
    static void appPort (KirinHyphaProcessorBase& p, std::unique_ptr<hypha::app_compare::PostHelperProcessorPort> port)
    { p.postAppPort = std::move (port); }
    static void pendingAppReturn (KirinHyphaProcessorBase& p, std::uint64_t epoch)
    {
        p.postAppLocalDawWitness.begin (p.hostProcessHeartbeatValue());
        p.postAppReturnAfterCallback.store (p.hostProcessHeartbeatValue());
        p.postAppReturnRequested.store (epoch);
    }
    static bool refreshAppReturn (KirinHyphaProcessorBase& p, const hypha::app_compare::PostAppSnapshot& app)
    {
        p.refreshPostAppReturn (app);
        return p.postAppLocalDawWitness.request() != 0 || p.postAppReturnRequested.load() != 0;
    }
    static bool heldForRecord (KirinHyphaProcessorBase& p) { return p.heldFormat.held; }
    static void applyAfterRecord (KirinHyphaProcessorBase& p) { p.applyHeldFormatIfRecordReleased(); }
    static kirin::HeldFormat& heldFormat (KirinHyphaProcessorBase& p) { return p.heldFormat; }
    static const void* engine (KirinHyphaProcessorBase& p) { return p.hyphaHandle; }
    static const juce::CriticalSection& engineOwnership (KirinHyphaProcessorBase& p) { return p.engineSwapLock; }
    static bool preRingMissing (const KirinHyphaProcessorBase& p) { return p.liveCompare.preRingMissing.load(); }
    static void preRingRetryNow (KirinHyphaProcessorBase& p) { p.liveCompare.preRingRetryAtMs = 0.0; }
    static auto appFacts (KirinHyphaProcessorBase& p) { return p.currentPostAppHostFacts(); }
   #endif
    static bool startRecord (KirinHyphaProcessorBase& processor)
    { return kirin_hypha_test_start_record (processor.hyphaHandle); }
    static bool recordReady (KirinHyphaProcessorBase& processor)
    { return kirin_hypha_test_record_ready (processor.hyphaHandle); }
    static std::uint64_t oversizedDrops (KirinHyphaProcessorBase& processor)
    { return kirin_hypha_test_oversized_drops (processor.hyphaHandle); }
    static std::uint32_t heartbeat (KirinHyphaProcessorBase& processor)
    { return kirin_hypha_test_heartbeat (processor.hyphaHandle); }
    static void setPrecisionScratchFramesForTest (KirinHyphaProcessorBase& processor, int frames)
    { processor.precisionScratchFrames = frames; }
    static bool waitAnalysisInput (KirinHyphaProcessorBase& processor, std::uint32_t timeoutMillis)
    { return kirin_hypha_test_wait_analysis_input (processor.hyphaHandle, timeoutMillis); }
    static bool waitAnalysisExchange (KirinHyphaProcessorBase& processor, std::uint32_t timeoutMillis, bool endpoint)
    { return kirin_hypha_test_wait_analysis_exchange (processor.hyphaHandle, timeoutMillis, endpoint); }
    static bool bindW5Clock (KirinHyphaProcessorBase& processor, std::uint64_t (*clock)())
    { return kirin_hypha_test_bind_w5_clock (processor.hyphaHandle, clock); }
    static bool w5HeartbeatLive (KirinHyphaProcessorBase& processor)
    { return kirin_hypha_test_w5_heartbeat_live (processor.hyphaHandle); }
    static bool analysisInputDrained (KirinHyphaProcessorBase& processor)
    { return kirin_hypha_test_analysis_input_drained (processor.hyphaHandle); }
   #endif
    // qualified = a Pro Tools build (the measured 26.4.0.5 by default, or another build's version);
    // otherwise an AAX host that is not Pro Tools (no certificate, no bound). All of them feed the
    // AAX Perceptual route, as prepareToPlay does for every AAX host.
    static void configureAaxClock (KirinHyphaProcessorBase& processor, bool qualified = true,
                                   const char* version = "26.4.0.5")
    {
        const auto certificate = hypha::live_compare_clock_policy::classify (
            juce::AudioProcessor::wrapperType_AAX, "Pro Tools", version, 48000);
        processor.liveCompare.clockAuthority = qualified ? static_cast<std::uint8_t> (certificate.authority) : 0;
        processor.liveCompare.maximumDelaySamples = qualified ? certificate.maximumDelaySamples : 0;
        kirin_hypha_set_aax_analysis_ingress (processor.hyphaHandle, true,
                                              processor.role == KirinHyphaProcessorBase::Role::Post);
    }
    static void isolatedAudioUnit (KirinHyphaProcessorBase& processor, bool apart) { processor.isolatedAudioUnit = apart ? 1 : 0; }
    static auto midRestore (KirinHyphaProcessorBase& processor)
    { processor.stateInformationSeen.store (true); return processor.liveCompare.authority.restoringState(); }
    static void savedStateWaited (KirinHyphaProcessorBase& processor, double ms) { processor.savedStateWaitSinceMs -= ms; }
    static void enableFixtureWrites (KirinHyphaProcessorBase& processor)
    { processor.enableWritesNow(); }
    static void serviceTiming (KirinHyphaProcessorBase& processor)
    { processor.serviceLiveCompare(); }
    static void serviceCandidate (KirinHyphaProcessorBase& processor)
    { processor.serviceCandidateCompare(); }
    static void serviceContentTiming (KirinHyphaProcessorBase& processor)
    { processor.serviceLiveContentTiming(); }
    static void serviceProcessorTimer (KirinHyphaProcessorBase& processor)
    { processor.timerCallback(); }
    static bool wholeSpanEnabledForTest (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.renderer.wholeMatch.enabled(); }
    static std::uint64_t wholeSpanPublishedForTest (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.renderer.wholeMatch.snapshot(); }
    static std::uint64_t wholeSpanConsumedForTest (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.renderer.wholeMatch.frames(); } // message thread only
    static bool liveCompareNeedsService (KirinHyphaProcessorBase& processor)
    { return processor.liveCompareNeedsService(); }
    static const juce::CriticalSection& handleOwnership (KirinHyphaProcessorBase& processor)
    { return processor.handleLock; }
    // What the Reference asks of its processor from under its own locks.
    static bool answersReference (KirinHyphaProcessorBase& p)
    { (void) p.externalOutputStates(); (void) p.setReferenceAuditionGate (false); (void) p.setVersionBlindExclusion (false); return true; }
    static bool localBlindCaptureRunning (const KirinHyphaProcessorBase& processor)
    { return processor.localBlindCapture.running(); }
    static void retirePreparedFormatRing (KirinHyphaProcessorBase& processor)
    { processor.stopLiveCompareForFormatChange(); }
    // Exercise the real publication slot and service path without requiring OS shared memory.
    // This mapping has no PCM; it must never stand in for a successful LISTEN/BLIND test.
    static bool publishUnmappedRing (KirinHyphaProcessorBase& processor)
    {
        auto& slot = processor.liveCompare.ring;
        slot.retire();
        return slot.collect() && slot.publish (std::make_unique<hypha::live_compare::SharedRingMapping>());
    }
    static void fadePending (KirinHyphaProcessorBase& processor, bool pending)
    { processor.liveCompare.preAudible.store (pending); }
    static void callbackTime (KirinHyphaProcessorBase& processor, std::uint64_t nanos)
    { processor.liveCompare.lastCallbackNanos.store (nanos); }
    static std::uint64_t gainReceipt (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.gainReceipt.load (std::memory_order_acquire); }
    // What MATCH off kept for MATCH on.
    static hypha::live_compare::ProcessorState::MatchMemory& matchMemory (KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.matchMemory; }
    static void traceForTest (KirinHyphaProcessorBase& processor, std::unique_ptr<hypha::chain_trace::Recorder> trace)
    { processor.liveCompare.trace = std::move (trace); }
    static auto publishedRing (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.ring.borrowControl(); }
    static bool ringStorageRetained (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.ring.hasStorage(); }
    static bool chunkProven (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.chunkPosition.proven(); }
    static auto& w5Watch (KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.w5Watch; }
    static std::uint64_t w5PdcControl (const KirinHyphaProcessorBase& processor, std::uint64_t now) noexcept
    { return processor.nativeHostContext.reaper.currentW5Control (now); }
    static void completeW5RestoreFence (KirinHyphaProcessorBase& processor) noexcept
    {
        // The real restore's first state transition, without doing non-RT XML or I/O in this hook.
        const auto restore = processor.liveCompare.authority.restoringState();
    }
    static bool timingRingPublished (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.ring.hasPublishedRealtime(); }
    static hypha::live_compare::AnalysisClockReading aaxLocalClock (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.analysisClock.local; }
    static hypha::live_compare::AnalysisClockReading aaxPairedClock (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.analysisClock.paired; }
    // The public shell getter is POST-only; diagnostics need both real ingress counters.
    static bool analysisStats (const KirinHyphaProcessorBase& processor, KirinSpectrumStats& stats)
    {
        return processor.hyphaHandle != nullptr
            && kirin_hypha_spectrum_stats (processor.hyphaHandle, &stats);
    }

    static hypha::HostProcessClock hostProcessClock (const KirinHyphaProcessorBase& processor)
    { return processor.readHostProcessClock(); }
    // Drive the production input/timing/analysis transaction while another audition owns output.
    static void processAaxAnalysisWithOtherOutputOwner (KirinHyphaProcessorBase& processor,
                                                       juce::AudioBuffer<float>& buffer)
    {
        const auto clock = processor.readHostProcessClock();
        const auto frames = static_cast<std::uint64_t> (buffer.getNumSamples());
        const bool admitted = processor.feedMeasurementInput (buffer, clock, 0, buffer.getNumSamples(),
            clock.positionSamples, frames, false, nullptr);
        processor.processLiveCompare (buffer, clock, false, false, true);
        processor.pushPairedAnalysis (admitted ? frames : 0, static_cast<std::uint32_t> (buffer.getNumChannels()), 0);
    }

    static void timingObservation (KirinHyphaProcessorBase& processor,
        hypha::live_compare::RecoveryReason reason, std::uint8_t authority)
    {
        auto& state = processor.liveCompare;
        state.clockAuthority = authority;
        state.sessionActive.store (true);
        state.selection.select (true);
        state.preWaiting.store (true);
        state.observationReason.store (reason);
    }
    static hypha::live_compare::OffsetEstimate noticeContent (KirinHyphaProcessorBase& processor, std::int64_t lag = 96)
    {
        hypha::live_compare::OffsetEstimate e;
        e.determined = true; e.sampleRate = processor.preparedFormat.sampleRate > 0
            ? processor.preparedFormat.sampleRate : 96000; e.peak = 0.4; e.dominance = 20;
        e.lagFrames = lag; e.clockK = 4096; e.blockFrames = 512;
        e.stopGeneration = processor.liveCompare.contentHold.generation();
        e.timelineGeneration = processor.liveCompare.timelineGeneration.load();
        e.alignContext = processor.liveCompare.alignContext();
        e.alignRevision = processor.liveCompare.renderer.alignRevision();
        processor.noticeLiveCompareContentTiming (e);
        return e;
    }
    static void blindWaiting (KirinHyphaProcessorBase& processor, hypha::live_compare::BlindStage stage)
    { processor.liveCompare.blindStage = stage; }
    static void compensationDisabled (KirinHyphaProcessorBase& processor, bool disabled)
    { processor.kirinHostDelayCompensationStateChanged (!disabled); }
    static hypha::live_compare::OffsetEstimate jumpFacts (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.contentJumpFacts; }
    // Each new clock mapping (or a block that fails its sample check) opens a new content check.
    static std::uint64_t blindHostPosition (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.blindAnswerPosition().host; }

    static std::uint64_t alignRevision (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.renderer.alignRevision(); }
    static void clearContent (KirinHyphaProcessorBase& processor)
    { processor.liveCompare.contentHold.clear (processor.liveCompare.contentHold.generation()); }
    // Simulate invalidation immediately after the publisher's final context check. The real RT
    // entry must reject this stale tuple too, even before the service timer can retire it.
    static void settleContent (KirinHyphaProcessorBase& processor) { processor.liveCompare.contentStep.settled = true; }
    static void publishMeasuredAlign (KirinHyphaProcessorBase& processor, const hypha::live_compare::OffsetEstimate& estimate)
    { processor.liveCompare.renderer.requestAlign (hypha::live_compare::alignValue (estimate.lagFrames), estimate.alignContext, estimate.alignRevision); }
    // Advance only the local counter to model a long-lived instance, before any audio is fed.
    static void advanceReaperOrigin (KirinHyphaProcessorBase& processor, std::int64_t frames)
    {
        const hypha::HostAuxiliaryClock raw { 0, hypha::AuxiliaryClockSource::vst3Continuous, false };
        while (frames > 0)
        {
            const auto count = static_cast<std::int32_t> (std::min (frames, std::int64_t (INT32_MAX)));
            processor.liveCompare.clock.next (raw, count, true);
            frames -= count;
        }
    }
    static void assignBlind (KirinHyphaProcessorBase& processor, bool firstPre)
    { processor.liveCompare.blind.start (firstPre); }
    static auto alignmentHearingForTest (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.blindHearing.read(); }
   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    struct AnswerEvidence { std::uint64_t command, generation, clock, hearingNow; int fade, frames; bool bounded; int relistenStart; };
    // The synthetic host is the sole Audio writer and calls this only outside its callback.
    static AnswerEvidence answerEvidenceForTest (const KirinHyphaProcessorBase& processor)
    {
        const auto& blind = processor.liveCompare.blind;
        return { blind.answerCommand, blind.answerGeneration, blind.answerClock,
                 processor.liveCompare.blindHearing.generation(), blind.answerWarmFrames, blind.answerFrames, blind.answerBounded, blind.relistenStartingSource };
    }
   #endif
    static std::uint64_t blindCorrectionGenerationForTest (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.blindHearing.generation(); }
   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    static void advanceBlindCreditSequenceForTest (KirinHyphaProcessorBase& processor)
    { processor.liveCompare.blind.playedSequence.fetch_add (1, std::memory_order_acq_rel); }
   #endif
    static auto alignmentHearingCommandForTest (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.blind.command().word; }
    static bool confirmAlignmentForTest (KirinHyphaProcessorBase& processor, std::int64_t frames, bool verifySamples = false)
    {
        using namespace hypha::live_compare;
        OffsetEstimate estimate;
        estimate.determined = true; estimate.sampleRate = 48000; estimate.peak = 0.8; estimate.dominance = 20;
        estimate.alignContext = processor.liveCompare.alignContext();
        estimate.alignRevision = processor.liveCompare.renderer.alignRevision();
        estimate.stopGeneration = processor.liveCompare.contentHold.generation();
        estimate.timelineGeneration = processor.liveCompare.timelineGeneration.load();
        OffsetMonitor::Step step; step.settled = true; step.sampleRate = 48000; step.lagFrames = -frames; step.verifySamples = verifySamples;
        return processor.alignLiveCompare (step, estimate);
    }
    static void deferContentMonitorForTest (KirinHyphaProcessorBase& processor)
    { processor.liveCompare.contentMonitorNext = std::numeric_limits<std::uint64_t>::max(); }
    // Single-thread synthetic fixture preparation only. The actual processor/renderer is non-const;
    // its public accessor is read-only to product callers. Never call this alongside Audio.
    static hypha::live_compare::RendererAlignment& prepareAlignmentForTest (KirinHyphaProcessorBase& processor)
    { return const_cast<hypha::live_compare::RendererAlignment&> (processor.liveCompare.renderer.alignState()); }
    static hypha::live_compare::AlignValue keptAlignmentForTest (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.preAlign.keptValue(); }
    static hypha::live_compare::AlignContext alignmentContextForTest (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.alignContext(); }
    static bool awaitingAlignmentListener (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.preAlign.awaitsListener(); }
    static bool alignmentHistoryValid (const KirinHyphaProcessorBase& processor)
    { return processor.liveCompare.renderer.historyView().kValid; }
    static void heldGains (KirinHyphaProcessorBase& processor)
    {
        processor.lastPlaying.store (true);
        processor.liveCompare.gain.store (0.75f);
        processor.liveCompare.postTarget.store (0.5f);
        processor.liveCompare.postActual.store (0.5f);
    }
    static bool serviceTimerRunning (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.isTimerRunning(); }
    static int serviceTimerInterval (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.getTimerInterval(); }
   #if ! defined (KIRIN_HYPHA_U07Q)
    // SIGNAL passive observation keeps the 4 Hz idle timer while the host format is supported (B-10962).
    static bool signalEndpointNeedsService (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.signalMeasureCallback.needsService(); }
    static auto& measurePassiveForTest (KirinHyphaProcessorBase& processor) noexcept
    { return processor.signalMeasureCallback.passiveBlocks; }
   #endif
    static bool serviceUpdatePending (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.isUpdatePending(); }
    static bool retainsFadeSource (const KirinHyphaProcessorBase& processor) noexcept
    {
        const auto mapping = processor.liveCompare.ring.borrowControl();
        return processor.liveCompare.ring.hasPublishedRealtime() && mapping != nullptr
            && mapping->ring() != nullptr && mapping->ring()->header.demand.load() == 1;
    }
    static void configureLogicClock (KirinHyphaProcessorBase& processor)
    {
        const auto policy = hypha::live_compare_clock_policy::classify (
            juce::AudioProcessor::wrapperType_AudioUnit, "Logic Pro", "12.2", 48000);
        processor.liveCompare.clockAuthority = static_cast<std::uint8_t> (policy.authority);
    }
    static bool configureStudioProClock (KirinHyphaProcessorBase& processor) noexcept
    { return configureVst3Clock (processor, "Studio Pro", "8.1.2.113407"); }
    static bool configureReaperClock (KirinHyphaProcessorBase& processor) noexcept
    {
        if (!configureVst3Clock (processor, "REAPER", "7.71")) return false;
        processor.nativeHostContext.reaper.prepare (true);
        return true;
    }
    static bool candidateHistoryValid (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.renderer.historyView().kValid; }
    static const auto& candidateStateForTest (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.candidate; }
    static bool candidateTailLeaseAvailable (KirinHyphaProcessorBase& processor)
    {
        const juce::ScopedLock guard (processor.handleLock);
        std::uint64_t scope = 0;
        if (!kirin_hypha_begin_local_blind (processor.hyphaHandle, &scope)) return false;
        auto* hold = kirin_hypha_candidate_tail_begin (processor.hyphaHandle);
        const bool acquired = hold != nullptr;
        if (hold) kirin_hypha_candidate_tail_end (hold);
        const bool released = kirin_hypha_end_local_blind (processor.hyphaHandle, scope);
        return acquired && released;
    }
    static auto& mutableCandidateStateForTest (KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.candidate; }
    static void failBlindPreparation (KirinHyphaProcessorBase& processor, hypha::live_compare::RecoveryReason reason)
    {
        const auto command = processor.liveCompare.blindTiming.command();
        processor.liveCompare.blindTiming.observe (command, false, reason, command.requiredAdmission);
    }
    static int reaperRestrictionForTest (const KirinHyphaProcessorBase& processor) noexcept
    { return static_cast<int> (processor.nativeHostContext.reaper.restriction()); }
    static bool configureVst3Clock (KirinHyphaProcessorBase& processor,
                                    const char* name, const char* version) noexcept
    {
        const auto certificate = hypha::live_compare_clock_policy::classify (
            juce::AudioProcessor::wrapperType_VST3, name, version, 48000);
        if ((! hypha::live_compare::certifiedVst3Analysis (certificate.authority)
             && certificate.authority != hypha::live_compare::ClockAuthority::cubaseCycleContent)
            || certificate.maximumDelaySamples != 0) return false;
        processor.liveCompare.clockAuthority = static_cast<std::uint8_t> (certificate.authority);
        processor.liveCompare.maximumDelaySamples = certificate.maximumDelaySamples;
        if (hypha::live_compare::certifiedVst3Analysis (certificate.authority))
            kirin_hypha_set_content_analysis_ingress (processor.hyphaHandle,
                processor.role == KirinHyphaProcessorBase::Role::Post);
        return true;
    }

    static hypha::live_compare::BlindCommand command (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.blind.command(); }

    // Message thread only. Inspect the queued result before a host reset invalidates delivery.
    static bool appliedNamedMatchReady (const KirinHyphaProcessorBase& processor, std::uint64_t generation)
    {
        const auto& state = processor.liveCompare;
        const auto& plan = state.namedMatchPlan;
        return state.namedMatchReady && !state.namedMatchPending && state.namedMatchApplied
            && plan.generationBound && plan.generation == generation && !plan.needsApproval
            && plan.failure == hypha::live_compare::MatchFailure::none;
    }

    // Only after real BLIND admission; exercise both random outcomes before its first callback.
    static void assignBlindForTest (KirinHyphaProcessorBase& processor, bool firstPre) noexcept
    { processor.liveCompare.blind.start (firstPre); }

    static int audible (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.blind.view().audible; }

    static hypha::live_compare::BlindView blindTrial (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.blind.view(); }

    // Snapshot/callback interruption test only: no pair, PCM mapping or MATCH acquisition.
    // Successful LISTEN/MATCH/BLIND admission remains covered by the shared-memory fixtures.
    static void seedBlindStatusFixture (KirinHyphaProcessorBase& processor)
    {
        auto& state = processor.liveCompare;
        state.authority.arm (state.authority.ticket());
        state.sessionActive.store (true);
        state.matchRetained.store (true);
        state.matched.store (true);
        state.gainApproval.authority.store (state.authority.ticket());
        state.matchGeneration.store (state.sessionGeneration.load());
        state.matchRun.store (state.playbackRun.load());
        state.gainReceipt.store (state.gainRevision.load());
        state.blindGainRevision.store (state.gainRevision.load());
        state.blind.start (true);
        state.blindStage = hypha::live_compare::BlindStage::active;
    }

    static bool initialObservationRequested (const KirinHyphaProcessorBase& processor) noexcept
    {
        return processor.liveCompare.ring.hasPublishedRealtime()
            && processor.liveCompare.preparation.initialRequested.load (std::memory_order_acquire);
    }
    static std::atomic<std::uint64_t>& gainRevision (KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.gainRevision; }
    // Whether a block during a gain writer still outputs the last whole tuple (INV-LC26, B-1772).
    static bool lastWholeGainsUsable (const KirinHyphaProcessorBase& processor) noexcept
    { return processor.liveCompare.lastGains.coherent && ! processor.liveCompare.blindLevel.pending(); }
    struct TimingAdmission { std::uint64_t request, receipt, authority; };
    static TimingAdmission timingAdmission (const KirinHyphaProcessorBase& processor) noexcept
    {
        const auto& state = processor.liveCompare;
        return { state.blindTimingRequest.load (std::memory_order_acquire),
            state.blindTimingReceipt.load (std::memory_order_acquire),
            state.blindTimingAuthority.load (std::memory_order_acquire) };
    }
    // The Blind preparation's own proof. The audio thread sets it only in a block that accepted the
    // timing without a loss; an accepted verdict alone can come from a block that also lost it.
    static bool blindPreparationProven (const KirinHyphaProcessorBase& processor) noexcept
    { return (processor.liveCompare.blindTiming.command().word & 2u) != 0; }
    struct AudioView
    {
        bool preAudible = false, matchReady = false, matched = false;
        bool active = false, finishing = false, preWaiting = false;
        float gain = 1.0f, postActual = 1.0f, postTarget = 1.0f;
        hypha::live_compare::Verdict verdict = hypha::live_compare::Verdict::noClock;
    };
    static AudioView audioView (const KirinHyphaProcessorBase& processor) noexcept
    {
        const auto& state = processor.liveCompare;
        const auto permission = state.authority.ticket();
        const auto gains = hypha::live_compare::readGainSnapshot (state);
        const bool permitted = state.authority.permitted();
        AudioView result;
        result.finishing = state.completion.pending();
        result.active = ! result.finishing && permitted && state.sessionActive.load (std::memory_order_acquire);
        result.preAudible = permitted && state.preAudible.load (std::memory_order_acquire);
        result.preWaiting = permitted && state.preWaiting.load (std::memory_order_acquire);
        result.matched = permitted && gains.coherent && gains.retained
            && state.matched.load (std::memory_order_acquire)
            && state.matchGeneration.load (std::memory_order_acquire) == state.sessionGeneration.load (std::memory_order_acquire)
            && state.matchRun.load (std::memory_order_acquire) == state.playbackRun.load (std::memory_order_acquire);
        result.verdict = static_cast<hypha::live_compare::Verdict> (state.verdict.load (std::memory_order_acquire));
        result.matchReady = permitted && hypha::live_compare::currentGainReceipt (state, gains)
            && result.verdict == hypha::live_compare::Verdict::accepted;
        result.gain = gains.pre; result.postActual = state.postActual.load (std::memory_order_acquire);
        result.postTarget = gains.coherent ? gains.post : result.postActual;
        std::atomic_thread_fence (std::memory_order_acquire);
        if (gains.revision != state.gainRevision.load (std::memory_order_acquire))
            result.matched = result.matchReady = false;
        if (permission != state.authority.ticket() || ! state.authority.permitted())
            result.active = result.preAudible = result.matched = result.matchReady = false;
        return result; // no message-thread Blind stage, string or mutable renderer state
    }
};
