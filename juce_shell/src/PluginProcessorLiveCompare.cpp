#include "PluginProcessor.h"
#include "live_compare/LiveCompareRendererLease.h"

#include <chrono>
#include <cmath>
#include <thread>
#include <tuple>

// Live PRE/POST compare, stage 1 (AGENTS R-12, INV-LC1 to INV-LC3). PRE owns a ring for its own
// identity; POST opens it for an explicit user session and plays PRE only where the correspondence
// is proven. Everything here that maps, names or waits runs on the message thread.
namespace
{
using hypha::live_compare::SharedRingMapping;
using Slot = hypha::local_blind::CountedPublicationSlot<SharedRingMapping>;

// Non-RT: an Audio Thread reader leaves the slot within one callback; wait for it briefly.
bool collectWithin (Slot& slot)
{
    for (int attempt = 0; attempt < 200; ++attempt)
    {
        if (slot.collect())
            return true;
        std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }
    return false;
}

bool publishMapping (Slot& slot, std::unique_ptr<SharedRingMapping> mapping)
{
    slot.retire();
    return collectWithin (slot) && slot.publish (std::move (mapping));
}

}

void KirinHyphaProcessorBase::startPreparedFormatServices()
{
    startLocalBlindCaptureForPreparedFormat();
    prepareLiveCompareForPreparedFormat();
}

void KirinHyphaProcessorBase::prepareLiveCompareForPreparedFormat()
{
    stopCandidateReceiver();
    liveCompare.postLevel.configure (preparedFormat.sampleRate);
    // PRE stamps a ring for its identity and the prepared rate once its writes are enabled. Any
    // ring it still owns closes first: the name is never re-stamped under a live mapping, and a
    // POST holding the old one sees its owner go.
    if (role != Role::Pre || ! stereoWorkflowsSupported() || persistInstanceId.isEmpty())
        return;
    liveCompare.ring.retire();
    if (! collectWithin (liveCompare.ring))
        return;
    auto mapping = std::make_unique<SharedRingMapping>();
    const auto key = hypha::live_compare::pairKeyForPreInstance (persistInstanceId.toStdString());
    // INV-LC9: a PRE that is one channel of a multi-mono set says so, and POST refuses it with the
    // reason. The set is complete by now: writes are enabled well after the host creates it.
    const auto source = aaxMultiMonoMember() ? hypha::live_compare::ringSourceMultiMono : 0u;
    if (mapping->create (key, static_cast<std::uint32_t> (preparedFormat.sampleRate), source))
    {
        mapping->ring()->header.candidate.hostInactive.store (!liveCompare.candidate.hostActive.load (std::memory_order_acquire), std::memory_order_release);
        liveCompare.ring.publish (std::move (mapping));
    }
}

void KirinHyphaProcessorBase::stopLiveCompareForFormatChange()
{
    endCandidateCompare(); // its capture exclusion stays held until the return has drained
    stopCandidateReceiver();
    if (role == Role::Post)
    {
        liveCompare.preparation.retire();
        liveCompare.loopBlock.store (hypha::live_compare::LoopPairingBlock::none, std::memory_order_relaxed);
        stopLiveCompare (hypha::live_compare::RecoveryReason::formatChanged);
        if (!candidateMeasurementIsolated())
        { liveCompare.ring.retire(); collectWithin (liveCompare.ring); }
        liveCompare.preAudible.store (false, std::memory_order_release);
    }
    else
    {
        liveCompare.ring.retire();
        collectWithin (liveCompare.ring);
    }
}
hypha::live_compare::StartResult KirinHyphaProcessorBase::startLiveCompare (std::optional<std::uint64_t> pressedTicket,
                                                                            bool lastSide, bool captureListenSpan)
{
    const juce::ScopedLock pairLock (automaticPair.lock);
    using hypha::live_compare::StartResult;
    const auto permission = pressedTicket.value_or (liveCompare.authority.ticket());  // arm below uses this same one
    serviceLiveCompare();
    if (role != Role::Post)
        return StartResult::notPost;
    // A host may re-prepare on its own thread. Rate, channels, their prepare, the engine's enable and
    // the PRE this start is for are read as one under its lock, and once more before the ring opens.
    const auto format = [this] { const juce::ScopedLock formatLock (handleLock);
        return std::tuple (preparedFormat.sampleRate, static_cast<int> (preparedFormat.channelRoles.size()),
                           liveCompare.formatGeneration.load (std::memory_order_acquire),
                           writesEnabled.load (std::memory_order_acquire), liveComparePreInstance()); };
    const auto started = format(); const auto rate = static_cast<std::uint32_t> (std::get<0> (started));
    const auto& pre = std::get<4> (started);
    if (! std::get<3> (started) || permission != liveCompare.authority.ticket())
        return StartResult::notReady;  // a restore or pair change since the press, checked under the pair lock
    if (! liveCompareSupported())
        return StartResult::unsupportedLayout;
    const auto admission = liveCompareAdmission (false);
    if (admission != StartResult::started) return admission;
    if (pre.isEmpty())
        return StartResult::noPair;
    // Each admitted candidate start owns a fresh alignment, even for the same peer. A correction this
    // same candidate confirmed under the same pair and format is carried across; the content service
    // uses it only under the same host conditions (INV-LC28).
    if (! liveCompare.candidate.selectedPre.empty())
    {
        // The Audio Thread learns of the restart before it can see the new format.
        auto before = liveCompare.alignFormat.load (std::memory_order_acquire);
        do liveCompare.renderer.alignState().readiness.carryInto (before + 1);
        while (! liveCompare.alignFormat.compare_exchange_weak (before, before + 1, std::memory_order_acq_rel));
        liveCompare.preAlign.candidateRestarted (before, permission, hypha::live_compare::pairKeyForPreInstance (pre.toStdString()));
    }
    stopLiveCompare();
    if (! hypha::live_compare::prepareRendererAfterLease (liveCompare.ring,
            liveCompare.preAudible.load (std::memory_order_acquire), collectWithin,
            [&] {
                liveCompare.renderer.prepare (juce::jmax (getBlockSize(), 16384), std::get<0> (started));
                liveCompare.renderer.wholeMatch.prepare (captureListenSpan && wholeMatchPreferred() && liveCompare.candidate.selectedPre.empty(),
                    rate, std::get<1> (started));
            }))
        return StartResult::notReady;
    auto mapping = std::make_unique<SharedRingMapping>();
    const auto key = hypha::live_compare::pairKeyForPreInstance (pre.toStdString());
    if (const auto opened = mapping->openForListen (key, rate); opened != SharedRingMapping::OpenResult::opened)
        return opened == SharedRingMapping::OpenResult::rateMismatch
            || std::get<2> (format()) != std::get<2> (started) ? StartResult::formatChanged : StartResult::preUnavailable;
    if ((mapping->ring()->header.source.load (std::memory_order_acquire) & hypha::live_compare::ringSourceMultiMono) != 0)
        return StartResult::preMultiMono;
    liveCompare.preparation.initialRequested.store (true, std::memory_order_release);
    liveCompare.selection.select (lastSide && liveCompare.listenPre.load (std::memory_order_acquire));
    liveCompare.observationReason.store (hypha::live_compare::RecoveryReason::none, std::memory_order_release);
    { // each session approves its own MATCH; never publish a split gain tuple
        hypha::live_compare::GainUpdate update (liveCompare.gainRevision);
        if (! update) return StartResult::notReady;
        liveCompare.gain.store (1.0f, std::memory_order_release);
        liveCompare.listenBasePost = liveCompare.postTarget.load (std::memory_order_acquire); // MATCH off returns here
    }
    mapping->requestPcm();
    // Each opened reader owns one demand reference; closing another POST cannot clear it.
    if (liveCompare.alignPeer.exchange (key, std::memory_order_acq_rel) != key)
    {
        if (liveCompare.candidate.selectedPre.empty())
            liveCompare.alignFormat.fetch_add (1, std::memory_order_acq_rel);
        liveCompare.contentHold.stopped();
    }
    if (hypha::live_compare::beforeListenPublicationForTest) hypha::live_compare::beforeListenPublicationForTest();
    { // The ring opens only for the prepare, engine and PRE this start read; a later prepare finds it open and ends it.
        const juce::ScopedLock formatLock (handleLock);
        if (const auto current = format(); current != started)
        { stopLiveCompare(); return hypha::live_compare::changedListenHostLayout (started, current) ? StartResult::formatChanged : StartResult::notReady; }
        if (! publishMapping (liveCompare.ring, std::move (mapping))) return StartResult::notReady;
        if (! liveCompare.authority.arm (permission)) { stopLiveCompare(); return StartResult::notReady; }
        liveCompare.waitNotice.begin (hypha::live_compare::callbackWallNanos());
        liveCompare.sessionActive.store (true, std::memory_order_release);
        liveCompare.blindTimingAuthority.store (permission, std::memory_order_relaxed);
        liveCompare.blindTimingRequest.fetch_add (1, std::memory_order_release);
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // 仕様 A：live 比較を始めたら、停止前の Reference の選択へ自動で戻さない。
    if (referenceAuditionController != nullptr) referenceAuditionController->forgetHeldAudition();
   #endif
    requestServiceTimer();
    return StartResult::started;
}

void KirinHyphaProcessorBase::stopLiveCompare (hypha::live_compare::RecoveryReason reason)
{
    if (role != Role::Post)
        return;
    endCandidateCompare();
    if (liveCompare.sessionActive.load (std::memory_order_acquire))
    {
        const auto command = liveCompare.blind.command();
        if (command.active() && reason != hypha::live_compare::RecoveryReason::none)
            liveCompare.blind.invalidate (command, reason);
        else if (liveCompare.blindStage != hypha::live_compare::BlindStage::idle
                 && liveCompare.blindPreparationReason == hypha::live_compare::RecoveryReason::none)
            liveCompare.blindPreparationReason = reason;
        const auto terminalReason = liveCompare.blind.view().reason;
        liveCompare.selection.end (command.active() && terminalReason != hypha::live_compare::RecoveryReason::none
            ? terminalReason : liveCompare.blindStage != hypha::live_compare::BlindStage::idle
                && liveCompare.blindPreparationReason != hypha::live_compare::RecoveryReason::none
                ? liveCompare.blindPreparationReason : reason);
    }
    liveCompare.sessionActive.store (false, std::memory_order_release);
    liveCompare.renderer.wholeMatch.suspend();
    liveCompare.listenSession.fetch_add (1, std::memory_order_acq_rel); // a new LISTEN begins after this stop
    liveCompare.namedMatchPending = liveCompare.namedMatchReady = false;
    liveCompare.blindTiming.end();
    liveCompare.cancelTimingAdmission();
    liveCompare.preparation.initialRequested.store (false, std::memory_order_release);
    liveCompare.sessionGeneration.fetch_add (1, std::memory_order_acq_rel);
    liveCompare.matched.store (false, std::memory_order_release);
    liveCompare.matchRetained.store (false, std::memory_order_release);
    liveCompare.matchOff.store (false, std::memory_order_release);
    if (liveCompare.blindStage != hypha::live_compare::BlindStage::idle
        && liveCompare.blindStage != hypha::live_compare::BlindStage::finishing)
        liveCompare.blindStage = hypha::live_compare::BlindStage::invalidated;
    liveCompare.blind.end();
    liveCompare.selection.end();
    // Keep PRE publishing and the renderer lease until the next proven blocks have faded to POST.
    // Failed timing still takes the renderer's immediate safe POST path.
    liveCompare.preWaiting.store (false, std::memory_order_release);
    requestServiceTimer();
}

void KirinHyphaProcessorBase::selectLiveComparePre (bool pre) noexcept
{
    if (role == Role::Post && liveCompare.sessionActive.load (std::memory_order_acquire)
        && liveCompare.authority.permitted()
        && ! liveCompare.completion.pending() && ! liveCompare.blind.command().active())
    {
        liveCompare.selection.select (pre);
        // The next LISTEN starts here (INV-LC4). BLIND and A/B choices are not LISTEN's.
        if (! candidateCompareActive() && liveCompare.blindStage == hypha::live_compare::BlindStage::idle)
            liveCompare.listenPre.store (pre, std::memory_order_release);
    }
}
void KirinHyphaProcessorBase::setLiveCompareGain (float linear) noexcept
{
    if (std::isfinite (linear) && linear > 0.0f && linear <= 16.0f)
    {
        hypha::live_compare::GainUpdate update (liveCompare.gainRevision);
        if (! update) return;
        liveCompare.matched.store (false, std::memory_order_release);
        liveCompare.matchRetained.store (false, std::memory_order_release);
        liveCompare.matchOff.store (false, std::memory_order_release);
        liveCompare.gain.store (linear, std::memory_order_release);
    }
}

hypha::live_compare::MatchResult KirinHyphaProcessorBase::measureLiveCompare(bool selectedSpan)
{
    using namespace hypha::live_compare;
    MatchResult result;
    if (role != Role::Post || !liveCompare.sessionActive.load(std::memory_order_acquire)
        || !liveCompare.authority.permitted()) return result;
    const auto generation = liveCompare.sessionGeneration.load(std::memory_order_acquire);
    liveCompare.ring.withControlReader([&](const SharedRingMapping& mapping)
    {
        const auto* ring = mapping.ring();
        if (ring == nullptr || ring->header.ownerClosed.load(std::memory_order_acquire) != 0) return;
        {
            const juce::ScopedTryLock formatLock (handleLock);
            if (!formatLock.isLocked() || formatChangeHeld.load(std::memory_order_acquire)) return;
        } // analysis uses leased storage and the channels LISTEN started with, not a long mutex
        result = selectedSpan && !candidateCompareActive() && liveCompare.renderer.wholeMatch.enabled()
            ? measureWholeLiveMatch(*ring, mapping.rate()) : computeMatch(*ring, liveCompare.renderer, mapping.rate());
        const auto compensation = liveCompare.compensationState.load(std::memory_order_acquire);
        if (ring->header.ownerClosed.load(std::memory_order_acquire) != 0 || (compensation & 1u) != 0
            || (result.compensationProofBound && result.compensationProof != compensation)) result = {};
    });
    if (generation != liveCompare.sessionGeneration.load(std::memory_order_acquire)
        || !liveCompare.authority.permitted()) return {};
    result.generation = generation;
    result.generationBound = true;
    return result;
}
// Message thread. A plan that needs approval takes the user's choice: lower POST with PRE at its
hypha::live_compare::MatchApplication KirinHyphaProcessorBase::applyLiveCompareMatch (const hypha::live_compare::MatchPlan& plan,
                                                     hypha::live_compare::MatchChoice choice)
{
    const juce::ScopedTryLock formatLock (handleLock);
    using hypha::live_compare::MatchChoice; using hypha::live_compare::MatchFailure;
    if (!formatLock.isLocked() || formatChangeHeld.load(std::memory_order_acquire)) return { MatchFailure::stale };
    if (role != Role::Post || ! liveCompare.sessionActive.load (std::memory_order_acquire)
        || liveCompare.completion.pending() || liveCompare.blind.command().active()
        || ! liveCompare.authority.permitted()
        || (plan.generationBound && plan.generation != liveCompare.sessionGeneration.load (std::memory_order_acquire)))
        return { MatchFailure::stale };
    const auto failure = hypha::live_compare::validateMatchPlan (plan, choice); if (failure != MatchFailure::none) return { failure };
    if (const auto history = liveCompare.renderer.historyView(); plan.proofBound
        && (! history.kValid || history.proof != plan.proof || history.preRun != plan.preRun)) return { MatchFailure::stale };
    const bool lower = choice == MatchChoice::lowerPost;
    const double preDb = lower ? 0.0 : plan.preGainDb;
    const double postDb = lower ? plan.lowerPostGainDb : plan.postGainDb;
    const auto linear = [] (double db) { return static_cast<float> (std::pow (10.0, db / 20.0)); };
    const auto wantedPost = std::min (1.0f, linear (postDb));
    // A second MATCH may have approved more attenuation while a menu/plan was pending.
    // Only END/RETURN can raise POST; remeasure a stale plan rather than undo that approval.
    if (wantedPost > liveCompare.postTarget.load (std::memory_order_acquire))
        return { MatchFailure::stale };
    bool applied = false;
    liveCompare.ring.withControlReader([&](const SharedRingMapping& mapping)
    {
        const auto* ring = mapping.ring();
        // The session and PRE's clock, run and owner: before the commit lock, and again under it.
        // PRE is another audio thread and can still move its clock after the second check; the level
        // measured over what was played stays the approved one.
        const auto current = [&]
        {
            if (ring == nullptr || ring->header.ownerClosed.load (std::memory_order_acquire) != 0
                || wantedPost > liveCompare.postTarget.load (std::memory_order_acquire)
                || ! liveCompare.sessionActive.load (std::memory_order_acquire)
                || ! liveCompare.authority.permitted() || liveCompare.completion.pending()
                || (plan.generationBound && plan.generation != liveCompare.sessionGeneration.load (std::memory_order_acquire)))
                return false;
            if (! plan.proofBound && ! plan.wholeOwnerBound) return true;
            const auto history = liveCompare.renderer.historyView();
            if (! history.kValid || history.proof != plan.proof || history.preRun != plan.preRun) return false;
            return ! plan.wholeOwnerBound || (history.preClock == plan.wholePreClock
                && hypha::live_compare::wholeProofCurrent (*ring, history)
                && plan.wholeOwner.same (hypha::live_compare::gainIdentity (*ring, liveCompare.authority.ticket())));
        };
        if (! current()) return;
        const auto currentOwner = hypha::live_compare::gainIdentity (*ring, liveCompare.authority.ticket());
        hypha::live_compare::beforeLiveMatchCommitLock();
        const std::lock_guard<std::recursive_mutex> commitLock (liveCompare.matchCommitLock);
        const auto compensation = liveCompare.compensationState.load(std::memory_order_acquire);
        if ((compensation & 1u) != 0 || (plan.compensationProofBound && compensation != plan.compensationProof)
            || ! current()) return; // no revision was opened for a rejected proof
        hypha::live_compare::GainUpdate update (liveCompare.gainRevision);
        if (!update || wantedPost > liveCompare.postTarget.load(std::memory_order_acquire)) return;
        liveCompare.gainApproval.bind (currentOwner);
        liveCompare.ceilingLinear.store (linear (plan.ceilingDbtp), std::memory_order_release);
        liveCompare.gain.store (linear (preDb), std::memory_order_release);
        liveCompare.postTarget.store (wantedPost, std::memory_order_release);
        liveCompare.matchRun.store (liveCompare.playbackRun.load (std::memory_order_acquire), std::memory_order_release);
        liveCompare.matchGeneration.store (plan.generationBound ? plan.generation
            : liveCompare.sessionGeneration.load (std::memory_order_acquire), std::memory_order_release);
        liveCompare.matchLimited.store (choice == MatchChoice::limitPre, std::memory_order_release);
        liveCompare.matched.store (true, std::memory_order_release);
        liveCompare.matchRetained.store (true, std::memory_order_release);
        liveCompare.matchOff.store (false, std::memory_order_release); // a new MATCH replaces one turned off
        liveCompare.matchPeakDbtp = plan.prePeakDbtp; // MATCH on checks a kept boost from here
        applied = true;
    });
    return {applied ? MatchFailure::none : MatchFailure::stale};
}

// INV-LC16: AUTO ramps only PRE; approved ceiling and POST stay fixed.
bool KirinHyphaProcessorBase::followLiveCompareGain (double preDb)
{
    if (role != Role::Post || ! liveCompare.sessionActive.load (std::memory_order_acquire)
        || ! liveCompare.authority.permitted()
        || liveCompare.completion.pending() || liveCompare.blindStage != hypha::live_compare::BlindStage::idle
        || ! liveCompare.matched.load (std::memory_order_acquire) || ! std::isfinite (preDb) || std::abs (preDb) > 24.0)
        return false;
    hypha::live_compare::GainUpdate update (liveCompare.gainRevision);
    if (! update || ! liveCompare.matched.load (std::memory_order_acquire)
        || liveCompare.matchGeneration.load() != liveCompare.sessionGeneration.load()
        || liveCompare.matchRun.load() != liveCompare.playbackRun.load()
        || ! liveCompare.authority.permitted()) return false;
    liveCompare.gain.store (static_cast<float> (std::pow (10.0, preDb / 20.0)), std::memory_order_release);
    return true;
}

// INV-LC8: Pro Tools says its delay compensation as a whole is on or off (JUCE patch 0009, AAX
// only, off the Audio Thread). While it is off the positions POST sees are not compensated, so no
// clock can prove the correspondence: POST sounds and PRE waits until it is on again.
void KirinHyphaProcessorBase::kirinHostDelayCompensationStateChanged (bool enabled)
{
    const std::lock_guard<std::recursive_mutex> commitLock (liveCompare.matchCommitLock); // non-RT, never waits for a measurement
    const auto old = liveCompare.compensationState.load(std::memory_order_relaxed);
    const auto off = static_cast<std::uint64_t>(!enabled);
    if ((old & 1u) != off) liveCompare.compensationState.store(((old & ~std::uint64_t{1}) + 2) | off, std::memory_order_release);
}

// INV-LC9: Pro Tools names this instance's group once, before the first prepare (JUCE patch 0010).
void KirinHyphaProcessorBase::kirinHostInstanceGroup (juce::uint64 group, bool valid)
{
    liveCompare.aaxGroup.assign (static_cast<std::uint64_t> (group), valid);
}

// Message thread, the explicit RETURN: POST rises back to its normal level over half a second (INV-LC14).
void KirinHyphaProcessorBase::returnLiveComparePostToNormal() noexcept
{
    finishLiveCompare();
}
// Message thread: all comparison surfaces read the same callback result.
bool KirinHyphaProcessorBase::analysisPairingLoopBlocked() const noexcept
{
    return analysisPairingLoopBlock() != hypha::live_compare::LoopPairingBlock::none;
}
hypha::live_compare::LoopPairingBlock KirinHyphaProcessorBase::analysisPairingLoopBlock() const noexcept
{
    return role == Role::Post ? liveCompare.loopBlock.load (std::memory_order_relaxed)
                             : hypha::live_compare::LoopPairingBlock::none;
}
bool KirinHyphaProcessorBase::takeLiveComparePreWait() noexcept
{
    return liveCompare.preWaitSeen.exchange (false, std::memory_order_acq_rel);
}
bool KirinHyphaProcessorBase::liveCompareSupported() const noexcept
{
    // INV-LC9: AAX offers the live compare on stereo instances and on the only instance of its
    // group, as on a mono track, so PRE and POST never mix across the channels of a multi-mono set.
    return role == Role::Post && stereoWorkflowsSupported() && ! aaxMultiMonoMember()
        && hypha::live_compare::sharedRingAvailable();
}
// Message thread. What POST measured between PRE's callback and its own over the last seconds
// (LiveCompareChainTiming.h). A reading for the screen only: nothing decides or switches on it.
hypha::live_compare::ChainTimingView KirinHyphaProcessorBase::chainTimingView() const noexcept
{
    hypha::live_compare::ChainTimingReport report;
    if (role != Role::Post || ! liveCompare.chain.read (report))
        return {};
    return hypha::live_compare::summarise (report, preparedFormat.sampleRate,
                                          hypha::live_compare::callbackWallNanos());
}
// INV-LC9: a mono AAX instance that the host does not show to be the only one of its group: one
// channel of a multi-mono set, or a host that names no groups. Pro Tools processes the channels of
// a set on parallel threads (G1 record, section 10), so no instance can switch them all in a block.
bool KirinHyphaProcessorBase::aaxMultiMonoMember() const noexcept
{
    return wrapperType == wrapperType_AAX && getTotalNumInputChannels() < 2 && ! liveCompare.aaxGroup.alone();
}
// Message thread. A session belongs to the PRE ring it opened: a changed or cleared pair, or a PRE
// that closed that ring (re-prepared, removed), ends it. Returns true when it ended the session.
bool KirinHyphaProcessorBase::serviceLiveCompare()
{
    serviceCandidateCompare();
    // Only the message thread changes stages or retires a ring. RT permission was already
    // revoked by the host restore fence, even if this service has not run yet.
    const auto restore = liveCompare.authority.generation();
    const bool restored = role == Role::Post && restore != liveCompare.restoreServiced;
    liveCompare.restoreServiced = restore;
    if (restored)
    {
        ++liveCompare.blindPreparation;
        forgetBlindTrial();
        stopLiveCompare (restore == liveCompare.pairRevocationGeneration.load (std::memory_order_acquire)
            ? hypha::live_compare::RecoveryReason::pairChanged
            : hypha::live_compare::RecoveryReason::restored); // holds POST and explicit END
    }
    // INV-LC14: half a second without a callback means nothing sounds (the DAW stopped), so END's
    // return finishes now; the first block after the quiet rises at once.
    if (role == Role::Post && liveCompare.completion.pending() && hypha::live_compare::quietSince (
            liveCompare.lastCallbackNanos.load (std::memory_order_acquire), hypha::live_compare::callbackWallNanos()))
        if (hypha::live_compare::GainUpdate update (liveCompare.gainRevision); update)
        {
            liveCompare.postTarget.store (1.0f, std::memory_order_release);
            liveCompare.postActual.store (1.0f, std::memory_order_release);
            liveCompare.preAudible.store (false, std::memory_order_release); // nothing to fade: a new LISTEN starts now
            liveCompare.preWaiting.store (false, std::memory_order_release);
            liveCompare.quietReturn.fetch_add (1, std::memory_order_acq_rel);
            liveCompare.completion.complete (liveCompare.completion.command());
        }
    if (role == Role::Post && liveCompare.completion.receipt() > liveCompare.finishServiced)
    {
        liveCompare.finishServiced = liveCompare.completion.receipt();
        stopLiveCompare();
        liveCompare.blindStage = hypha::live_compare::BlindStage::idle;
        liveCompare.selection.select (false);
        liveCompare.blind.reset();
        forgetBlindTrial();
        liveCompare.blindPreparationReason = hypha::live_compare::RecoveryReason::none;
    }
    const bool inactive = ! liveCompare.sessionActive.load (std::memory_order_acquire);
    // PRE owns its publication for the prepared format, independently of POST session/fade state.
    // This retirement manages only POST's reader and renderer lease.
    if (role == Role::Post && inactive && ! candidateMeasurementIsolated() && ! liveCompare.completion.pending()
        && ! liveCompare.preAudible.load (std::memory_order_acquire))
    {
        liveCompare.ring.retire();
        collectWithin (liveCompare.ring);
    }
    if (liveCompare.blindScope != 0 && inactive
        && ! liveCompare.completion.pending()
        && ! liveCompare.preAudible.load (std::memory_order_acquire)
        && ! candidateMeasurementIsolated() && releaseLocalBlindProductScope (liveCompare.blindScope))
        liveCompare.blindScope = 0;
    if (role != Role::Post || ! liveCompare.sessionActive.load (std::memory_order_acquire))
    {
        if (role == Role::Post)
        {
            const auto pre = writesEnabled.load (std::memory_order_acquire) && liveCompareSupported()
                ? liveComparePreInstance() : juce::String();
            liveCompare.preparation.service (pre.isNotEmpty()
                ? hypha::live_compare::pairKeyForPreInstance (pre.toStdString()) : 0,
                static_cast<std::uint32_t> (preparedFormat.sampleRate), liveCompare.authority.ticket());
        }
        return restored;
    }
    const auto pre = liveComparePreInstance();
    auto mapping = liveCompare.ring.borrowControl();
    const bool current = mapping != nullptr && mapping->ring() != nullptr && pre.isNotEmpty()
        && hypha::live_compare::pairKeyForPreInstance (pre.toStdString()) == mapping->key()
        && mapping->ring()->header.ownerClosed.load (std::memory_order_acquire) == 0;
    if (current)
        return false;
    const bool pairChanged = mapping != nullptr && (pre.isEmpty()
        || hypha::live_compare::pairKeyForPreInstance (pre.toStdString()) != mapping->key());
    mapping.reset();
    stopLiveCompare (pairChanged ? hypha::live_compare::RecoveryReason::pairChanged
                                : hypha::live_compare::RecoveryReason::preUnavailable);
    return true;
}
#include "live_compare/LiveCompareProcessorStatus.h"
#include "live_compare/LiveCompareMatchToggle.h"
#include "live_compare/CandidateProcessorControl.h"
