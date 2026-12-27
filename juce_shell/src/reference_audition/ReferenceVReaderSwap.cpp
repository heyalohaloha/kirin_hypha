#include "ReferenceRuntimeV2Controller.h"
#include <limits>
#include "ReferenceCopyCorrespondence.h"

namespace hypha::reference_audition
{
void RuntimeV2Controller::claimVReaderSwap (SwapClock::time_point now)
{
    if (vSwap || !versionComparison || !workerSource
        || preparedWorkspace || songBankRetiringSinceMs || swapSerial == UINT64_MAX) return;
    const juce::ScopedLock lock (stateLock);
    const auto use = bSelected.load() ? DeviceUse::normal
                   : blind.auditioning() ? DeviceUse::blind : DeviceUse::press;
    if (use == DeviceUse::press && (!pressGeneration || pressGeneration != normalSelectionTicket()
        || !currentPages().needsReplacement())) return;
    const auto opened = currentPages().tryOpenedPinnedSource();
    if (!opened || opened->owner->hasPrivateCopy() || !opened->owner->openedDevice()) return;
    const auto next = revision_detail::service().readVerifiedDevice (*workerSource);
    const auto& prior = *opened->owner->openedDevice();
    if (!next || next->generation <= prior.generation || next->authority != prior.authority
        || (use == DeviceUse::normal && next->invalidation != prior.invalidation)) return;

    const auto binding = readVersionBankBinding();
    DevicePagePreparation::Identity id {appliedConfigurationGeneration, workerSourceGeneration,
        auditionEpoch.load(), normalSelectionGeneration.load(), binding.mapping,
        activeOutputGateToken.load(), activePublishedSelectionKey, *opened, *next, use};
    RuntimeDevicePageProbe probe {{}, id, versionBlockFrames.load()};
    const auto view = readDeviceControlLocked (probe);
    if (!view || view->current.bank != binding.bank
        || (use != DeviceUse::normal && view->sourcePosition >= binding.bank->lengthInSamples())) return;
    const auto deadline = now + DevicePagePreparation::maximumBudget;
    DevicePagePreparation::Plan plan {id, sourceRepository, workerSource,
        requestedConfiguration.sampleRate, requestedConfiguration.channels, true,
        view->path.start, view->path.end, true, view->path.loops,
        {view->sourcePosition, probe.nextBlockFrames}, std::make_shared<revision_detail::DeviceReadWindow> (deadline)};
    if (!DevicePagePreparation::valid (plan)) return;
    // An invalid candidate cannot use the render callback's one pending
    // retirement observation or repeatedly replace it while nothing can move.
    auto& standby = nextPages();
    const auto reservation = discardedBank ? PageRetirementObservation::Ticket {}
                                           : requestBankRetirementObservation (standby);
    if (!discardedBank && !reservation.serial) return;
    if (use == DeviceUse::normal) swapNormalGeneration = id.normalSelection;
    pendingReads = plan.reads;
    pendingSwap = swapSerial + 1;
    binding.bank->noteReplacement (opened->openGeneration);
    binding.bank->suspendNormalRead (opened->openGeneration);
    vSwap.emplace (VReaderSwap {++swapSerial, binding.bank, &standby, reservation, std::move (plan),
        deadline, std::move (probe), false, {}});
}

void RuntimeV2Controller::admitVReaderSwap()
{
    if (!vSwap || vSwap->admitted) return;
    if (!vSwap->worker) vSwap->worker = DevicePagePreparation::acquire();
    if (!vSwap->worker) return;
    if (auto ticket = vSwap->worker->tryAdmit (vSwap->plan, vSwap->deadline))
    {
        vSwap->probe.ticket = *ticket;
        vSwap->admitted = true;
    }
}

bool RuntimeV2Controller::normalSwapSession (std::uint64_t selection) const
{
    const juce::ScopedLock lock (stateLock);
    return swapNormalGeneration && swapNormalGeneration == normalSelectionGeneration.load()
        && selection == requestedSelection.generation && bSelected.load();
}

void RuntimeV2Controller::cancelVReaderSwapLocked() noexcept
{
    if (pendingSwap && pendingReads) pendingReads->cancelled.store (true);
    pendingSwap = 0;
}

bool RuntimeV2Controller::deviceOwnerCurrent (const DevicePagePreparation::Identity& id) const noexcept
{
    if (auditionEpoch.load() != id.audition || normalSelectionTicket() != id.normalSelection
        || activeOutputGateToken.load() != id.outputGate || revokeAfterFade.load()) return false;
    switch (id.use)
    {
        case DeviceUse::normal:
            return bSelected.load() && !blind.ongoing() && activeAuditionEpoch.load() == id.audition;
        case DeviceUse::blind:
            return !bSelected.load() && blind.auditioning() && blind.matchesAuditionEpoch (id.audition)
                && blind.activeOutputGateToken() == id.outputGate;
        case DeviceUse::press:
            return !bSelected.load() && !blind.ongoing() && pressGeneration == id.normalSelection;
    }
    return false;
}

bool RuntimeV2Controller::ownsVReaderSwapLocked() const
{
    const auto& t = *vSwap;
    const auto& id = t.probe.identity;
    return pendingSwap == t.serial && requestedConfiguration.generation == id.configuration
        && requestedSelection.generation == id.selection && currentSnapshot.playbackIdentity == id.playback
        && workerSource == t.plan.receipt && activePages.load() == t.oldBank
        && t.oldBank->openGeneration() == id.previous.openGeneration && deviceOwnerCurrent (id);
}

bool RuntimeV2Controller::commitVReaderSwap()
{
    if (!vSwap || vSwap->decision != SwapDecision::pending || vSwap->superseded || !vSwap->staged) return false;
    auto& t = *vSwap;
    const auto& stage = *t.staged;
    const auto opened = t.standby->tryOpenedPinnedSource();
    if (!opened || opened->openGeneration != stage.open) return false;
    t.probe.nextBlockFrames = versionBlockFrames.load();
    if (t.plan.reads->cancelled.load() || !probeStagedDevicePagePreparation (t.probe, stage)) return false;
   #if JUCE_MAC
    if (!t.pathReader) t.pathReader = std::make_unique<revision_detail::DeviceIO> (
        t.plan.receipt->absolutePath, t.deadline, t.plan.reads->cancelled);
    revision_detail::DeviceIO::Binding binding (*t.pathReader);
   #endif
    if (!DevicePagePreparation::exactProofAfterRead (t.plan)) return false;

    std::shared_ptr<revision_detail::SourceSnapshot> displaced;
    const juce::ScopedTryLock state (stateLock);
    if (!state.isLocked()) return false;
    const juce::ScopedTryLock mapping (mappingWriteLock);
    if (!mapping.isLocked()) return false;
    // The mandatory path proof may span several audio blocks. Use the newest
    // coherent position/block after it, never a pre-I/O transport snapshot.
    t.probe.nextBlockFrames = versionBlockFrames.load();
    const auto view = readDeviceControlLocked (t.probe);
    if (!ownsVReaderSwapLocked() || !view
        || !probeStagedDevicePagePreparation (t.probe, stage)) return false;
    auto& service = revision_detail::service();
    return service.withVerifiedDevice (*t.plan.receipt, t.probe.identity.next, [&]
    {
        return service.snapshotCache().publishCheckedIf (*t.plan.receipt, opened->owner->openedSnapshot(), displaced, [&]
        {
            if (!deviceControlStillCurrent (t.probe, *view) || SwapClock::now() >= t.deadline) return false;
            mappingGeneration.fetch_add (1, std::memory_order_acq_rel);
           #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
            if (auto hook = beforeVSwapBankChangeForTest.load()) hook();
           #endif
            activatePageBank (*t.standby);
            mappingGeneration.fetch_add (1, std::memory_order_release);
            opened->owner->adoptForPlayback();
            t.plan.reads->adopted.store (true);
            pendingSwap = 0;
            t.decision = SwapDecision::committed;
            t.oldBank->cancelRefillForRetiredOpen (t.probe.identity.previous.openGeneration);
            return true;
        });
    });
}

AudioPages::Retirement RuntimeV2Controller::retireVReaderSwap (std::uint64_t serial)
{
    using Result = AudioPages::Retirement;
    if (!vSwap || vSwap->serial != serial) return Result::stale;
    auto& t = *vSwap;
    {
        const juce::ScopedLock lock (stateLock);
        if (t.decision == SwapDecision::pending || t.decision == SwapDecision::expiredAwaitingObservation)
        {
            if (ownsVReaderSwapLocked()) return Result::busy;
            t.decision = SwapDecision::cancelled;
        }
    }
    const bool committed = t.decision == SwapDecision::committed;
    if (!committed) t.plan.reads->cancelled.store (true);
    auto* bank = committed ? t.oldBank : t.standby;
    const auto open = committed ? t.probe.identity.previous.openGeneration
                                : t.staged ? t.staged->open : t.reservation.openGeneration;
    if (!committed && t.admitted && !t.staged)
        t.worker->tryCancel (t.probe.ticket, t.probe.identity);
    if (t.reservation.serial && bank->openGeneration() == open)
    {
        if (bank == activePages.load()) return Result::stale; // never close the exact active generation
        const auto result = bank->tryRetireVersion (open);
        if (result == Result::busy) return result;
        // 'stale' means a distinct generation is already installed. This
        // ticket no longer owns any reader there and must not block the next job.
    }
    if (!committed)
        t.oldBank->resumeNormalReadIfOwned (t.probe.identity.previous.openGeneration);
    {
        const juce::ScopedLock lock (stateLock);
        if (pendingReads == t.plan.reads)
        {
            pendingReads.reset();
            if (pendingSwap == t.serial) pendingSwap = 0;
        }
    }
    vSwap.reset();
    return Result::released;
}

bool RuntimeV2Controller::expireVReaderSwap (std::uint64_t serial, SwapClock::time_point now)
{
    const juce::ScopedLock lock (stateLock);
    if (!vSwap || vSwap->serial != serial || !ownsVReaderSwapLocked()) return false;
    auto& swap = *vSwap;
    const bool deferred = swap.decision == SwapDecision::expiredAwaitingObservation;
    if (!deferred && swap.decision != SwapDecision::pending) return false;
    const auto& proof = swap.probe.identity.next;
    const auto failure = proof.authority->unavailable.load();
    const bool healthy = !failure && proof.authority->invalidation.load() == proof.invalidation;
    if (!deferred && healthy && now < swap.deadline) return false;
    const bool readUnavailable = swap.plan.reads->unavailable.load();
    swap.decision = SwapDecision::expired;
    swap.plan.reads->cancelled.store (true);

    const bool isBlind = swap.probe.identity.use == DeviceUse::blind;
    const bool heldResume = swap.probe.identity.use == DeviceUse::press && pressRestoresHeld;
    if ((isBlind || heldResume) && healthy && !readUnavailable)
    {
        // The expired bank cannot commit. Only the decision to invalidate the
        // listening trial or fail a held resume may wait for a coherent observation.
        const auto postpone = [&]()
        {
            swap.decision = SwapDecision::expiredAwaitingObservation;
            return !deferred;
        };
        const juce::ScopedTryLock mapping (mappingWriteLock);
        const auto observation = inputObservationGeneration.load (std::memory_order_acquire);
        if (!mapping.isLocked() || (observation & 1u) != 0) return postpone();
        const auto playing = latestPlaying.load (std::memory_order_acquire);
        const auto host = latestHostPosition.load (std::memory_order_acquire);
        const auto frames = versionBlockFrames.load (std::memory_order_acquire);
        const auto length = swap.oldBank->lengthInSamples();
        const auto active = readVersionBankBinding();
        NormalPath path;
        const bool coherentPath = observation != 0 && length > 0 && frames > 0 && active.bank
            && readNormalPath (path) && path.pages == swap.oldBank
            && active.bank == path.pages && active.open == path.pageGeneration && active.mapping == path.mapping;
        const auto source = coherentPath ? path.position (host, true) : std::numeric_limits<std::int64_t>::min();
        const bool outside = source != std::numeric_limits<std::int64_t>::min()
            && (source >= length || source <= -static_cast<std::int64_t> (frames));
        const bool preserve = (isBlind && !playing)
            || (outside && deviceControlStillCurrent (swap.probe, {active, path, observation, source}));
        if (inputObservationGeneration.load (std::memory_order_acquire) != observation) return postpone();
        if (preserve && !swap.plan.reads->unavailable.load() && proof.authority->unavailable.load() == 0
            && proof.authority->invalidation.load() == proof.invalidation) return true;
    }
    if (failure) currentSnapshot.rejectionCode = sourceFailureCode (failure);
    if (vSwap->probe.identity.use == DeviceUse::press)
    {
        failedPress = pressGeneration;
        pressGeneration = 0;
        pressRestoresHeld = false;
    }
    else failClosedToA();
    return true;
}

const char* RuntimeV2Controller::versionResumePositionReason() const noexcept
{
    const auto observation = inputObservationGeneration.load (std::memory_order_acquire);
    if (observation == 0 || (observation & 1u) != 0 || !latestPositionValid.load (std::memory_order_acquire))
        return nullptr;
    NormalPath path;
    if (!readNormalPath (path) || !path.pages) return nullptr;
    const auto position = path.position (latestHostPosition.load (std::memory_order_acquire), true);
    const auto frames = versionBlockFrames.load (std::memory_order_acquire);
    const auto length = path.pages->lengthInSamples();
    const bool looksOutside = length > 0 && frames > 0 && position != std::numeric_limits<std::int64_t>::min()
        && (position >= length || position <= -static_cast<std::int64_t> (frames))
        && path.pageGeneration == path.pages->openGeneration()
        && path.mapping == mappingGeneration.load (std::memory_order_acquire)
        && observation == inputObservationGeneration.load (std::memory_order_acquire);
    if (!looksOutside) return nullptr;
    const auto proofCurrent = blind.snapshot().eligible && referenceCopyProofCurrent (versionComparison, copyCorrespondence.load (std::memory_order_acquire),
        contentMappingContinuity.load (std::memory_order_acquire), aCapture.continuity());
    if (observation != inputObservationGeneration.load (std::memory_order_acquire)
        || path.mapping != mappingGeneration.load (std::memory_order_acquire)) return nullptr;
    return proofCurrent ? "reference_resume_outside_version" : "reference_resume_realign_version";
}

void RuntimeV2Controller::serviceVReaderSwap (SwapClock::time_point now)
{
    releaseDiscardedBank();
    claimVReaderSwap (now);
    if (!vSwap) return;
    auto& t = *vSwap;
    expireVReaderSwap (t.serial, now);
    {
        const juce::ScopedLock lock (stateLock);
        if (t.decision == SwapDecision::pending && !ownsVReaderSwapLocked())
            t.decision = SwapDecision::cancelled;
    }
    if (t.decision != SwapDecision::pending)
    {
        retireVReaderSwap (t.serial);
        return;
    }
    const auto proof = revision_detail::service().readVerifiedDevice (*t.plan.receipt);
    if (proof && proof->generation > t.probe.identity.next.generation) t.superseded = true;
    if (t.superseded)
    {
        t.plan.reads->cancelled.store (true);
        if (t.admitted && !t.staged) t.worker->tryCancel (t.probe.ticket, t.probe.identity);
        if (!proof || swapSerial == UINT64_MAX) return;
        if (t.staged)
        {
            const auto open = t.staged->open;
            if (t.standby->openGeneration() == open
                && (t.standby == activePages.load()
                    || t.standby->tryRetireVersion (open) == AudioPages::Retirement::busy)) return;
            t.reservation = {}; // the retired open generation is no longer usable
            t.staged.reset();
        }
       #if JUCE_MAC
        t.pathReader.reset();
       #endif
        const juce::ScopedLock lock (stateLock);
        if (!ownsVReaderSwapLocked()) return;
        // A single post-ownership request is enough. Replacing it again
        // could discard an acknowledgement made between the two requests.
        t.reservation = discardedBank ? PageRetirementObservation::Ticket {}
                                      : requestBankRetirementObservation (*t.standby);
        t.worker.reset();
        pendingReads = t.plan.reads = std::make_shared<revision_detail::DeviceReadWindow> (t.deadline);
        t.serial = pendingSwap = ++swapSerial;
        t.probe.identity.next = t.plan.identity.next = *proof;
        t.admitted = t.superseded = false;
    }
    if (!t.reservation.serial && !discardedBank)
        t.reservation = requestBankRetirementObservation (*t.standby);
    admitVReaderSwap();
    const bool alreadyStaged = t.staged.has_value();
    prepareVReaderSwap();
    if (alreadyStaged) commitVReaderSwap();
}

void RuntimeV2Controller::prepareVReaderSwap()
{
    if (!vSwap || !vSwap->admitted) return;
    auto& swap = *vSwap;
    std::optional<DeviceControlObservation> view;
    {
        const juce::ScopedLock lock (stateLock);
        const auto stamp = inputObservationGeneration.load();
        swap.probe.nextBlockFrames = versionBlockFrames.load();
        view = readDeviceControlLocked (swap.probe);
        if (!view || view->input != stamp) return;
    }
    const DevicePagePreparation::Position block {view->sourcePosition, swap.probe.nextBlockFrames};
    if (swap.staged)
    {
        swap.standby->tryRequestVersionPosition (swap.staged->open, block.start);
        return;
    }
    swap.staged = stageDevicePagePreparation (swap.probe, swap.reservation);
    if (!swap.staged)
        swap.worker->trySetPosition (swap.probe.ticket, swap.probe.identity, block);
}
}
