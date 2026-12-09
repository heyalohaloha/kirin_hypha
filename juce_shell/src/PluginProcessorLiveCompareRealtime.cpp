#include "PluginProcessor.h"
#include "live_compare/LiveCompareIdle.h"
#include "live_compare/AaxWrapProject.h"
#include "live_compare/LiveCompareInterruption.h"
#include "live_compare/LiveCompareWrapperNames.h"
// Audio Thread. Both roles advance their continuous clock and gap detector on every callback.
void KirinHyphaProcessorBase::processLiveCompare (juce::AudioBuffer<float>& buffer, const hypha::HostProcessClock& clock,
                                                  bool bypassed, bool nonRealtimeMode, bool outputTaken,
                                                  bool* ordinaryPostUnchanged) noexcept
{
    using Reason = hypha::live_compare::RecoveryReason;
    auto spanToken = liveCompare.renderer.wholeMatch.captureToken();
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    if (hypha::live_compare::afterWholeMatchTokenForTest) hypha::live_compare::afterWholeMatchTokenForTest();
   #endif
    const auto preparationCommand = liveCompare.blindTiming.command(); // fixed at callback opening
    const int frames = buffer.getNumSamples();
    const bool projectAnalysis = wrapperType == vst3Wrapper
        && liveCompare.clockAuthority == static_cast<std::uint8_t> (hypha::live_compare::ClockAuthority::certifiedProject);
    const auto continuous = liveCompare.clock.next (clock.auxiliary, frames, projectAnalysis);
    hypha::live_compare::BlockClock block;
    block.clock = continuous.samples;
    block.clockValid = continuous.valid;
    block.project = clock.positionSamples;
    // A render fallback is not an independent project witness for AU linear calibration.
    block.projectValid = clock.hasPosition && (wrapperType != auWrapper
        || clock.clockSource == KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE);
    if (projectAnalysis) block.projectValid = block.projectValid && clock.clockSource == KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
    block.playing = clock.playing;
    block.frames = frames;
    block.loop = clock.loop;
    if (wrapperType == aaxWrapper) hypha::live_compare::nameAaxWrapProject (block, preparedFormat.sampleRate);
    block.clockBasis = static_cast<std::uint8_t> (continuous.basis);
    block.clockAuthority = liveCompare.clockAuthority;
    block.maximumDelaySamples = liveCompare.maximumDelaySamples;
    block.presentationSource = clock.presentationSource;
    block.outputPresentationValid = clock.outputPresentationValid;
    block.outputPresentationSamples = clock.outputPresentationSamples;
    block.wallNanos = clock.callbackNanos != 0 ? clock.callbackNanos
                                               : hypha::live_compare::callbackWallNanos();
    block.thread = hypha::live_compare::callbackThread();
    if (continuous.valid) liveCompare.clockSeen.store (true, std::memory_order_relaxed);
    if (clock.outputPresentationValid) liveCompare.outputLatencySeen.store (true, std::memory_order_relaxed);
    const bool wallGap = liveCompare.gaps.observe (block.wallNanos, frames, preparedFormat.sampleRate);
    block.wallGap = wallGap;
    block.afterGap = hypha::live_compare::callbackGapBreaksContinuity (wallGap, continuous.basis);
    if (projectAnalysis) block.afterGap = liveCompare.reaperContinuity.breaks (block, wallGap, preparedFormat.sampleRate);
    const int channels = buffer.getNumChannels();
    const bool usable = ! bypassed && ! nonRealtimeMode && channels > 0 && channels <= 2;
    const auto reset = liveCompare.hostResetGeneration.load (std::memory_order_acquire);
    const bool hostReset = reset != liveCompare.hostResetSeen;
    liveCompare.hostResetSeen = reset;
    const auto stop = liveCompare.contentHold.generation();
    const bool notifiedStop = stop != liveCompare.stopSeen;
    liveCompare.stopSeen = stop;
    if (notifiedStop) liveCompare.wasPlaying = false;
    const bool callbackGap = block.afterGap;
    if (hostReset) block.afterGap = true;
    block.transportRestart = hostReset && notifiedStop;
    // Every reader below sees the same position; capture and Record keep the host's own report.
    const auto format = liveCompare.formatGeneration.load (std::memory_order_acquire);
    const bool formatChanged = format != liveCompare.formatSeen;
    if (formatChanged) liveCompare.chunkPosition.reset();
    liveCompare.formatSeen = format;
    liveCompare.chunkPosition.apply (block, preparedFormat.sampleRate);
    if (projectAnalysis) nativeHostContext.reaper.observe (block, preparedFormat.sampleRate, usable);
    auto* trace = liveCompare.trace ? liveCompare.trace->row() : nullptr;
    if (trace != nullptr)
    {
        trace->block = block; trace->blockSeen = true;
        trace->wallGap = wallGap; trace->outputTaken = outputTaken;
    }
    if (projectAnalysis)
    {
        const auto reading = hypha::live_compare::observeProjectAnalysis (liveCompare.projectAnalysisClock,
            block, clock, preparedFormat.sampleRate, usable, wallGap || hostReset);
        liveCompare.analysisClock.local = liveCompare.analysisClock.paired = reading;
    }
    if (wrapperType == aaxWrapper || wrapperType == auWrapper
        || liveCompare.clockAuthority
        == static_cast<std::uint8_t> (hypha::live_compare::ClockAuthority::certifiedContent))
        liveCompare.analysisClock.observeLocal (block, preparedFormat.sampleRate, usable);
    const bool w5 = projectAnalysis && usable && !outputTaken && !formatChanged && !notifiedStop;
    if (projectAnalysis) liveCompare.w5Facts.callbackId = 0;
    if (role == Role::Pre)
    {
        liveCompare.ring.withRealtime ([&] (SharedRingMapping& mapping)
        {
            if (auto* ring = mapping.ring(); ring != nullptr)
            {
                auto observed = block;
                if (! usable) observed.clockValid = false;
                hypha::live_compare::W5Published published;
                const auto fed = liveCompare.feeder.feed (*ring, observed, usable ? buffer.getArrayOfReadPointers() : nullptr, channels, w5 ? &published : nullptr);
                if (w5 && published.sequence) {
                    liveCompare.w5Facts = hypha::live_compare::makeW5LocalFacts (clock, block, liveCompare.analysisClock.local, hostProcessHeartbeatValue(), published.run, format, reset);
                    liveCompare.w5Facts.publisher = published;
                }
                if (trace != nullptr) trace->feed = fed;
                if (liveCompare.w5Watch.release.call)
                    hypha::live_compare::finishW5Pre (liveCompare, *ring, channels);
                processCandidateReceiver (*ring, block, buffer, usable, nonRealtimeMode);
            }
        });
        return;
    }
    // BLIND's preparation counts its 30 s of playback in these frames, never in wall time.
    if (block.playing && frames > 0) liveCompare.playedFrames.fetch_add (static_cast<std::uint64_t> (frames), std::memory_order_release);
    if (block.playing && ! liveCompare.wasPlaying)
        liveCompare.playbackRun.fetch_add (1, std::memory_order_acq_rel);
    if (! block.playing)
        liveCompare.contentHold.stopped();
    liveCompare.wasPlaying = block.playing;
    // INV-LC14: a rise is heard at once while the DAW is stopped. The first block after a quiet in which
    // the message thread finished END's return starts on POST and rises at once (nothing was heard in
    // the quiet); that return also ends the trial's quieter-side level.
    const auto previousCallback = liveCompare.lastCallbackNanos.load (std::memory_order_relaxed);
    liveCompare.lastCallbackNanos.store (block.wallNanos, std::memory_order_release);
    const auto quietReturn = liveCompare.quietReturn.load (std::memory_order_acquire);
    const bool quietReturned = quietReturn != std::exchange (liveCompare.quietReturnSeen, quietReturn);
    const bool quietResumed = quietReturned && hypha::live_compare::quietSince (previousCallback, block.wallNanos);
    if (quietReturned) liveCompare.blindLevel = {};
    liveCompare.postLevel.riseAtOnce (! block.playing || quietResumed);
    const bool contentNotice = liveCompare.contentHold.held(); // told after 3 s; never changes the output
    // INV-LC8: a change of the host's delay compensation moves POST's positions; K is proven again.
    const auto compensationRevision = block.compensationProof = liveCompare.compensationState.load (std::memory_order_acquire);
    const bool compensationOff = (compensationRevision & 1u) != 0;
    const bool compensationChanged = compensationOff != liveCompare.compensationWasOff || compensationRevision != liveCompare.compensationSeen;
    if (compensationChanged)
    {
        block.afterGap = true;
        liveCompare.compensationWasOff = compensationOff; liveCompare.compensationSeen = compensationRevision;
    }
    const bool timingEligible = usable && ! outputTaken && ! compensationOff
        && ! liveCompare.authority.restoring();
    bool analysisQualified = false;
    hypha::live_compare::W5Selection selected;
    if (w5) liveCompare.preparation.w5.withRealtime ([&] (const auto& binding) { selected = binding; });
    hypha::live_compare::TimingSnapshot peer;
    const auto timing = liveCompare.preparation.observe (block,
        static_cast<std::uint32_t> (preparedFormat.sampleRate), liveCompare.authority.ticket(),
        timingEligible,
        usable ? &liveCompare.chain : nullptr, &analysisQualified, trace != nullptr ? &trace->peer : w5 ? &peer : nullptr);
    if (w5 && timingEligible && timing.valid) {
        liveCompare.w5Facts = hypha::live_compare::makeW5LocalFacts (clock, block, liveCompare.analysisClock.local, hostProcessHeartbeatValue(), liveCompare.playbackRun.load(), format, reset);
        liveCompare.w5Facts.selection = selected;
        liveCompare.w5Facts.timing = timing;
        liveCompare.w5Facts.peerSnapshot = trace != nullptr ? trace->peer : peer;
    }
    if (trace != nullptr) { trace->block = block; trace->timing = timing; trace->timingSeen = true; }
    liveCompare.candidate.observeTail (block, static_cast<std::uint32_t> (preparedFormat.sampleRate), timingEligible);
    if (! projectAnalysis) liveCompare.analysisClock.observePair (block, timing, analysisQualified);
    const auto loopBlock = hypha::live_compare::pairingLoopBlock (block, wrapperType == auWrapper,
        wrapperType == aaxWrapper, timing, timingEligible);
    liveCompare.loopBlock.store (loopBlock, std::memory_order_relaxed);
    const bool cycleUnverified = loopBlock == hypha::live_compare::LoopPairingBlock::auCycle;
    const auto finishToken = liveCompare.completion.command();
    const bool finishing = liveCompare.completion.pending();
    const auto blindCommand = liveCompare.blind.command(); const auto hearingGeneration = liveCompare.blindHearing.generation();
    const auto delayMoved = liveCompare.blindReaperDelay.observe (blindCommand.active() ? blindCommand.epoch() : 0,
        hypha::live_compare::reaperProcessing (block) && block.playing && !block.loop.active
            && block.clockValid && block.projectValid && !block.runtimeExpired
            && !hypha::live_compare::reaperTokenAbsent (block), block.maximumDelaySamples);
    const bool discontinuity = ! block.playing || ! block.projectValid || ! block.clockValid || block.afterGap;
    if (discontinuity)
    {
        liveCompare.timelineGeneration.fetch_add (1, std::memory_order_acq_rel);
        liveCompare.sessionGeneration.fetch_add (1, std::memory_order_acq_rel);
    }
    if (discontinuity || liveCompare.matchRun.load (std::memory_order_acquire)
                           != liveCompare.playbackRun.load (std::memory_order_acquire)
        || liveCompare.matchGeneration.load (std::memory_order_acquire)
                           != liveCompare.sessionGeneration.load (std::memory_order_acquire))
    {
        liveCompare.matched.store (false, std::memory_order_release);
    }
    // Normal unity POST has no audition work. Preparation above remains continuous, including
    // the first LOOP; discontinuities still revoke MATCH before this branch. Never bypass a
    // published fade/ramp lease, a pending END, Blind or held/non-unity POST level.
    if (hypha::live_compare::unchangedUnityPostOnly (liveCompare, liveCompare.ring.hasPublishedRealtime(),
            finishing, blindCommand.active(), liveCompare.postLevel.value()))
    {
        liveCompare.preAudible.store (false, std::memory_order_release);
        liveCompare.preWaiting.store (false, std::memory_order_release);
        liveCompare.postActual.store (1.0f, std::memory_order_release);
        if (ordinaryPostUnchanged != nullptr)
            *ordinaryPostUnchanged = usable && ! outputTaken && block.playing && frames > 0;
        liveCompare.lastGains.coherent = false; // a later session never outputs an idle-time tuple
        if (liveCompare.w5Watch.release.call)
            hypha::live_compare::finishW5Post (liveCompare, hyphaHandle, channels, w5OrdinaryWatch());
        return;
    }
    liveCompare.w5Watch.finish();
    auto hearingClock = blindCommand.active() ? liveCompare.renderer.alignRevision() : 0;
    const auto hearingClockAtEntry = hearingClock;
    const bool hearingNotice = blindCommand.active() && liveCompare.preAlign.awaitsListener();
    // The idle subset grants no permission. During a short MATCH/AUTO write, output keeps the last whole tuple;
    // receipts, BLIND and the level commit still see the write, and no pending level rides a stale tuple.
    auto gains = hypha::live_compare::readGainSnapshot (liveCompare);
    const bool coherent = gains.coherent;
    if (coherent) liveCompare.lastGains = gains;
    else if (liveCompare.lastGains.coherent && ! liveCompare.blindLevel.pending()) gains = liveCompare.lastGains;
    const bool steady = gains.coherent; // a whole tuple for this block's output
    float postTarget = gains.post;
    const bool permitted = liveCompare.authority.permitted();
    const hypha::live_compare::Interruption interruption {
        permitted ? Reason::none : (liveCompare.pairRevocationGeneration.load (std::memory_order_acquire)
            == liveCompare.authority.generation() ? Reason::pairChanged : Reason::restored),
        bypassed, nonRealtimeMode, usable, outputTaken, block.playing, block.projectValid,
        block.clockValid, callbackGap, compensationOff };
    const auto selection = liveCompare.selection.command();
    const auto revision = gains.revision;
    const float gain = gains.pre, ceiling = gains.ceiling;
    const bool blindRejected = blindCommand.active()
        && (! permitted || ! liveCompare.blind.valid (blindCommand)
            || (coherent && liveCompare.blindGainRevision.load (std::memory_order_acquire) != revision));
    if (blindRejected)
    {
        const auto reason = interruption.reason (Reason::gainChanged);
        if (! finishing) liveCompare.blind.invalidate (blindCommand, reason);
    }
    const bool admitted = permitted && ! finishing && steady && ! blindRejected;
    const bool preSelected = admitted && (blindCommand.active() ? blindCommand.pre() : selection.pre());
    if (trace != nullptr && ! blindCommand.active()) // read, even when this callback cannot use the output
        hypha::chain_trace::observeNamedSelection (*trace, selection.word);
    // END first removes PRE, then returns POST. A closed/retired ring still returns normally.
    const float heldTarget = postTarget;
    if (finishing) postTarget = 1.0f;
    if (! steady) postTarget = liveCompare.postLevel.value();
    auto& level = liveCompare.blindLevel;
    if (level.pending() && (level.epoch != blindCommand.epoch()
        || (finishing && coherent && level.revision != revision)))
        level = {}; // a new trial, or END's own return
    const bool levelSame = coherent && level.pending() && level.revision == revision;
    const bool levelHeld = coherent && level.pending() && level.revision != revision;
    // Values for this whole block: the commit below may clear `level` before the hold path reads them.
    const float levelShift = level.shift, levelCap = level.post;
    const auto levelPost = [=] (float target)
    { return levelSame ? target * levelShift : levelHeld ? std::min (target, levelCap) : target; };
    const float levelGain = levelSame ? 1.0f : gain; // the ratio is 1/gain: PRE exactly at unity
    const bool blindLive = blindCommand.active() && ! blindRejected && ! finishing;
    bool rendered = false, preRemaining = false, hearingCommon = false, hearingActual = false, hearingChecked = false, hearingBounded = false, hearingObservedK = false;
    liveCompare.ring.withRealtime ([&] (SharedRingMapping& mapping)
    {
        auto* ring = mapping.ring();
        if (ring == nullptr)
            return;
        const auto candidateToken = liveCompare.candidate.token.load (std::memory_order_acquire);
        const bool candidateReturning = liveCompare.candidate.returning.load (std::memory_order_acquire);
        if (candidateToken != 0 && ! candidateReturning
            && liveCompare.alignmentConditions.observe (candidateToken, *ring, block, compensationChanged))
            liveCompare.alignFormat.fetch_add (1, std::memory_order_acq_rel);
        if (candidateToken != 0 && ! candidateReturning)
        {
            liveCompare.alignConditions.store (liveCompare.alignmentConditions.fingerprint(), std::memory_order_release);
            ring->header.candidate.refreshLease (candidateToken, usable && permitted && ! outputTaken ? block.wallNanos : 0);
        }
        if (candidateToken != 0)
        {
            auto& state = liveCompare.candidate;
            const auto returnContext = state.returnContext.load (std::memory_order_acquire);
            if (state.observedReturnContext != returnContext)
            {
                state.returnContinuity = {}; state.returnSettling = {};
                state.observedReturnContext = returnContext;
            }
            const bool returnTimingFresh = state.returnContinuity.currentProof (*ring, block, timing,
                static_cast<std::uint32_t> (preparedFormat.sampleRate));
            const bool returnProjection = state.returnContinuity.observe (candidateToken, block, timing, returnTimingFresh);
            if (candidateReturning)
            {
                bool returned = hypha::live_compare::candidateReturnReached (*ring, candidateToken, block, timing,
                    static_cast<std::uint32_t> (preparedFormat.sampleRate), returnProjection, returnTimingFresh);
                auto settled = block; // the wrap coordinates the observer's clock proof corroborates
                state.returnObserver.withRealtime ([&] (hypha::live_compare::CandidateReturnObserver& observer)
                {
                    auto observed = block;
                    observed.clockValid = observed.clockValid && timingEligible;
                    const bool drained = observer.reached (ring->header.candidate, candidateToken, observed,
                        static_cast<std::uint32_t> (preparedFormat.sampleRate));
                    returned = returned || drained;
                    settled = observer.coordinates (block);
                });
                state.quietFrames.store (state.returnSettling.advance (candidateToken, settled,
                    static_cast<std::uint32_t> (preparedFormat.sampleRate), returned, timingEligible,
                    ring->header.candidate.withdrawn (candidateToken)), std::memory_order_release);
                state.quietContext.store (returnContext, std::memory_order_release);
            }
        }
        if (! permitted || blindRejected || ! steady || quietResumed) liveCompare.renderer.silenceTransition();
        if (finishing && steady && liveCompare.renderer.hasPre()) postTarget = heldTarget;
        if (! usable || outputTaken)
        {
            // Offline render, bypass and another audition leave their input untouched.
            liveCompare.renderer.bypassTransition(); liveCompare.renderer.revokeTiming();
            liveCompare.reentry.lost (hypha::live_compare::TimelineBreak::unknown,
                permitted && !finishing && liveCompare.sessionActive.load (std::memory_order_acquire));
            const auto loss = bypassed ? Reason::bypassed : nonRealtimeMode ? Reason::offline
                : outputTaken ? Reason::outputTaken : Reason::formatChanged;
            liveCompare.blindTiming.observe (preparationCommand, false, interruption.reason (loss),
                liveCompare.blindTimingReceipt.load (std::memory_order_acquire));
            if (hypha::live_compare::endsComparison (loss)) liveCompare.selection.fail (selection, loss);
            liveCompare.blind.fallback (blindCommand, frames, preparedFormat.sampleRate);
            liveCompare.preAudible.store (false, std::memory_order_release);
            liveCompare.preWaiting.store (false, std::memory_order_release);
            return;
        }
        rendered = true;
        const bool namedEligible = permitted && liveCompare.sessionActive.load (std::memory_order_acquire)
            && ! finishing && ! liveCompare.blindTiming.failedAndOpen()
            && ring->header.ownerClosed.load (std::memory_order_acquire) == 0
            && (!coherent || !gains.retained || gains.identity.same (
                hypha::live_compare::gainIdentity (*ring, liveCompare.authority.ticket())));
        if (trace != nullptr && ! blindCommand.active()) hypha::chain_trace::acceptNamedSelection (*trace, admitted && namedEligible);
        const auto freshBlind = liveCompare.blindTimingRequest.load (std::memory_order_acquire);
        if (freshBlind != liveCompare.blindTimingSeen)
        {
            if (namedEligible && liveCompare.blindTimingAuthority.load (std::memory_order_acquire)
                == liveCompare.authority.ticket())
            {
                liveCompare.blindTimingSeen = freshBlind;
                liveCompare.renderer.renewNamedTiming();
                liveCompare.reentry.explicitlyRenew();
                liveCompare.preparation.initialRequested.store (true, std::memory_order_release);
                liveCompare.sessionGeneration.fetch_add (1, std::memory_order_acq_rel);
                liveCompare.matched.store (false, std::memory_order_release);
                liveCompare.blindTimingReceipt.store (freshBlind, std::memory_order_release);
            }
            else if (! permitted || ! liveCompare.sessionActive.load (std::memory_order_acquire)
                || finishing || blindCommand.active()) liveCompare.blindTimingSeen = freshBlind;
        }
        if (compensationChanged)
        {
            // The explicit host notification is known, unlike an unexplained callback hole.
            // OFF holds the selection; ON discards every old timing/measurement origin and
            // permits a new named admission. It grants neither PCM nor Blind permission.
            liveCompare.renderer.revokeTiming();
            liveCompare.reentry.lost (hypha::live_compare::TimelineBreak::compensationChanged,
                namedEligible && ! callbackGap && block.playing && block.clockValid && block.projectValid);
        }
        if (liveCompare.reentry.request (selection, namedEligible, liveCompare.renderer.needsNewAdmission()))
        {
            liveCompare.renderer.renewNamedTiming();
            liveCompare.preparation.initialRequested.store (true, std::memory_order_release);
        }
        if (permitted && liveCompare.preparation.initialRequested.load (std::memory_order_acquire)
            && liveCompare.renderer.adoptInitialTiming (*ring, block, timing))
            liveCompare.preparation.initialRequested.store (false, std::memory_order_release);
        spanToken = liveCompare.renderer.wholeMatch.admitted(spanToken,
            admitted && namedEligible && timingEligible && candidateToken == 0 && !candidateReturning);
        const float renderGain = levelGain, renderPost = levelPost (postTarget);
        auto report = liveCompare.renderer.render (*ring, mapping.key(), mapping.rate(), block,
                                                   buffer.getArrayOfWritePointers(), channels,
                                                   blindCommand.active() ? blindCommand.pre() : preSelected,
                                                   renderGain,
                                                   liveCompare.postLevel, renderPost,
                                                   ceiling, blindCommand.active() && ! blindRejected,
                                                   cycleUnverified ? Reason::cycleUnverified : Reason::none,
                                                   trace != nullptr ? &trace->decision : nullptr,
                                                   { liveCompare.alignContext (ring), liveCompareAutoAlign(), preSelected && ! compensationOff, true,
                                                     { candidateToken != 0 && ! candidateReturning, liveCompare.alignPeer.load (std::memory_order_acquire), liveCompare.alignConditions.load (std::memory_order_acquire), compensationRevision }, blindCommand.word },
                                                   // END releases proof authority while the audio return still needs its fade.
                                                   candidateReturning ? 0 : candidateToken, candidateToken != 0,
                                                   blindLive, spanToken);
        if (blindLive && coherent && report.levelShift < 1.0f)
            level = { blindCommand.epoch(), revision, report.levelShift, gains.post * report.levelShift };
        if (trace != nullptr)
        {
            trace->render = report; trace->renderSeen = true;
            trace->preGain = renderGain; trace->postGain = renderPost;
        }
        if (report.reason == Reason::loopUnproven
            || (hypha::live_compare::cubaseCycleClock (block) && report.reason == Reason::loopWaiting
                && timing.failure == hypha::live_compare::LoopEntryFailure::clockUnavailable)
            || (candidateToken != 0 && report.reason == Reason::notWritten
                && timing.failure != hypha::live_compare::LoopEntryFailure::none))
            report.reason = hypha::live_compare::recoveryReason (timing.failure);
        if (projectAnalysis && report.reason == Reason::loopTooShort) report.reason = Reason::reaperLoopTooShort;
        liveCompare.blindTiming.observe (preparationCommand,
            report.verdict == hypha::live_compare::Verdict::accepted,
            cycleUnverified || report.guardTripped || (report.timelineChanged && report.loss != hypha::live_compare::TimelineBreak::metadataPending)
                ? interruption.reason (report.reason) : interruption.reason(),
            liveCompare.blindTimingReceipt.load (std::memory_order_acquire));
        if (report.timelineChanged && ! discontinuity)
        {
            liveCompare.timelineGeneration.fetch_add (1, std::memory_order_acq_rel);
            liveCompare.sessionGeneration.fetch_add (1, std::memory_order_acq_rel);
            liveCompare.matched.store (false, std::memory_order_release);
        }
        if (report.timelineChanged)
        {
            liveCompare.reentry.lost (report.loss, namedEligible);
            if (report.loss == hypha::live_compare::TimelineBreak::sourceChanged)
                liveCompare.selection.fail (selection, report.reason);
        }
        const bool renewed = report.verdict == hypha::live_compare::Verdict::accepted
            && liveCompare.reentry.accepted (coherent
                && liveCompare.gainRevision.load (std::memory_order_acquire) == revision);
        if (renewed && namedEligible && gains.retained && liveCompare.matchRetained.load (std::memory_order_acquire)
            && gains.identity.same (hypha::live_compare::gainIdentity (*ring, liveCompare.authority.ticket()))
            && liveCompare.authority.permitted() && liveCompare.sessionActive.load (std::memory_order_acquire)
            && ! liveCompare.completion.pending()
            && liveCompare.gainRevision.load (std::memory_order_acquire) == revision)
        {
            liveCompare.matchRun.store (liveCompare.playbackRun.load (std::memory_order_acquire), std::memory_order_release);
            liveCompare.matchGeneration.store (liveCompare.sessionGeneration.load (std::memory_order_acquire), std::memory_order_release);
            liveCompare.matched.store (true, std::memory_order_release);
        }
        liveCompare.timingReentryPending.store (liveCompare.reentry.waiting(), std::memory_order_release);
        const bool gainCurrent = coherent && liveCompare.gainRevision.load (std::memory_order_acquire) == revision;
        preRemaining = liveCompare.renderer.hasPre();
        if (blindCommand.active() && ! blindRejected)
        {
            if (coherent && (!gainCurrent || liveCompare.blindGainRevision.load (std::memory_order_acquire) != revision))
                liveCompare.blind.invalidate (blindCommand, Reason::gainChanged);
            else if (report.verdict != hypha::live_compare::Verdict::accepted || report.guardTripped
                || report.preWaiting || report.alignWaiting || compensationOff || !coherent)
            {
                if (hypha::live_compare::endsComparison (report.reason))
                    liveCompare.blind.invalidate (blindCommand, report.reason);
                else liveCompare.blind.fallback (blindCommand, frames, preparedFormat.sampleRate, report.reason == Reason::ceiling);
            }
            else
            {
                using Source = hypha::live_compare::RenderReport::AudibleSource;
                const auto requested = blindCommand.pre() ? Source::pre : Source::post;
                hearingClock = liveCompare.renderer.alignRevision(); hearingObservedK = report.observedK;
                const bool path = blindLive && timingEligible && block.playing && gainCurrent && liveCompare.renderer.alignState().pathProven();
                const bool samePosition = hearingClock == hearingClockAtEntry && (hearingGeneration & 1u) == 0
                    && hearingGeneration == liveCompare.blindHearing.generation();
                hearingCommon = path && report.hearingAtPosition;
                hearingActual = report.stableSource && report.gainSettled && report.audibleSource == requested;
                hearingChecked = hearingCommon && samePosition; hearingBounded = path && samePosition && report.hearingBounded;
                liveCompare.blind.observe (blindCommand, hearingActual, false); // actual output is not answer credit
            }
        }
        if (gainCurrent && report.gainSettled && ! report.guardTripped)
            liveCompare.gainReceipt.store (revision, std::memory_order_release);
        liveCompare.verdict.store (static_cast<std::uint8_t> (report.verdict), std::memory_order_release);
        liveCompare.preAudible.store (report.preAudible, std::memory_order_release);
        const bool preHeldBack = report.preWaiting
            || (preSelected && compensationOff && ! report.guardTripped);
        liveCompare.preWaiting.store (preHeldBack, std::memory_order_release);
        liveCompare.observationReason.store (report.reason, std::memory_order_release);
        if (preHeldBack)
            liveCompare.preWaitSeen.store (true, std::memory_order_release);
    }); // render and attest separately: hearing never changes the written samples
    const auto fadeFrames = std::max (1, static_cast<int> (preparedFormat.sampleRate * 0.005 + 0.5));
    if (blindCommand.active()) liveCompare.blind.observeAnswer (blindCommand, !delayMoved && (hearingChecked || hearingBounded)
        && hearingGeneration == liveCompare.blindHearing.generation() && liveCompare.gainRevision.load (std::memory_order_acquire) == revision,
        hearingActual, hearingBounded, hearingGeneration, hearingClock, frames, fadeFrames, std::max (1, static_cast<int> (preparedFormat.sampleRate * hypha::live_compare::BlindHeardBoth::minimumSeconds)), liveCompare.blindAnswerPosition (hearingGeneration), hearingObservedK ? frames : 0);
    liveCompare.blindHearing.observe (hearingGeneration, blindCommand.word, frames, fadeFrames,
        hearingCommon && liveCompare.blind.valid (blindCommand) && liveCompare.blind.command().word == blindCommand.word,
        hearingActual, hearingClock, hearingNotice);
    if (level.pending() && coherent && ! finishing)
    {
        hypha::live_compare::GainUpdate update (liveCompare.gainRevision, revision);
        if (update)
        {
            if (level.revision == revision)
            {
                liveCompare.gain.store (1.0f, std::memory_order_release); // shift is 1/gain: exactly unity
                liveCompare.postTarget.store (level.post, std::memory_order_release);
                if (liveCompare.blindGainRevision.load (std::memory_order_acquire) == revision)
                    liveCompare.blindGainRevision.store (update.published(), std::memory_order_release);
            }
            else liveCompare.postTarget.store (std::min (gains.post, level.post), std::memory_order_release);
            level = {};
        }
    }
    // Out of a session POST keeps an approved attenuation until the explicit RETURN (INV-LC14).
    // Offline render, bypass and another audition's output are never touched.
    if (!rendered) liveCompare.renderer.wholeMatch.finish(spanToken, {}, false);
    if (! rendered && usable && ! outputTaken)
    {
        liveCompare.postLevel.apply (buffer.getArrayOfWritePointers(), channels, frames, levelPost (postTarget));
        if (blindCommand.active())
        {
            liveCompare.blind.invalidate (blindCommand, Reason::preUnavailable);
        }
    }
    liveCompare.waitNotice.observe (liveCompare.sessionActive.load (std::memory_order_acquire)
        && (!rendered || !usable || outputTaken || contentNotice || compensationOff || !coherent
            || (liveCompareAutoAlign() && liveCompare.renderer.alignPending())
            || liveCompare.verdict.load (std::memory_order_acquire)
                != static_cast<std::uint8_t> (hypha::live_compare::Verdict::accepted)
            || liveCompare.observationReason.load (std::memory_order_acquire) == Reason::ceiling
            || liveCompare.observationReason.load (std::memory_order_acquire) == Reason::nonFinite), block.wallNanos);
    if (! usable || outputTaken) liveCompare.postLevel.bypass();
    liveCompare.postActual.store (liveCompare.postLevel.value(), std::memory_order_release);
    if (finishing && usable && ! outputTaken && frames > 0)
    {
        if (postTarget == 1.0f)
        {
            hypha::live_compare::GainUpdate update (liveCompare.gainRevision);
            if (update) liveCompare.postTarget.store (1.0f, std::memory_order_release);
        }
        liveCompare.completion.observe (finishToken, true, preRemaining,
                                       liveCompare.postLevel.value());
    }
}
