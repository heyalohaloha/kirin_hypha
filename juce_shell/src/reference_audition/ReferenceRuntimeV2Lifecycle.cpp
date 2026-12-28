#include "ReferenceRuntimeV2Controller.h"
#include "ReferenceIdleWatch.h"
#include "../HyphaThreadName.h"
#include "ReferenceDevicePagePreparation.h"
#include "ReferenceMetricRuntime.h"
#include "ReferenceMetricSetRuntime.h"
#include "ReferenceTestCommitObserver.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace hypha::reference_audition
{
    namespace
    {
        constexpr int workerPollMs = 10;
        constexpr int workspacePolls = 50;
    }

    void RuntimeV2Controller::activatePageBank (AudioPages& bank) noexcept
    {
        const auto writing = versionComparison ? bankRetirement.beginActivation() : 0;
        activePages.store (&bank, std::memory_order_release);
        if (writing != 0) bankRetirement.finishActivation (writing);
    }

    PageRetirementObservation::Ticket RuntimeV2Controller::requestBankRetirementObservation (const AudioPages& bank) noexcept
    {
        // Only the owner of normal V's two stable banks can request this observation.
        if (!versionComparison || activePages.load (std::memory_order_acquire) == &bank) return {};
        const std::uint64_t slot = &bank == &pages ? 1 : &bank == &preparedPages ? 2 : 0;
        return bankRetirement.request (slot, bank.openGeneration());
    }

    bool RuntimeV2Controller::sawBankRetirementObservation (const PageRetirementObservation::Ticket& ticket) const noexcept
    {
        if (ticket.slot != 1 && ticket.slot != 2) return false;
        const auto& bank = ticket.slot == 1 ? pages : preparedPages;
        return activePages.load (std::memory_order_acquire) != &bank
            && bank.openGeneration() == ticket.openGeneration && bankRetirement.observed (ticket);
    }

    RuntimeV2Controller::VersionBankBinding RuntimeV2Controller::readVersionBankBinding() const noexcept
    {
        if (!versionComparison) return {};
        const auto activation = bankRetirement.activationStamp();
        const auto mapping = mappingGeneration.load (std::memory_order_acquire);
        if ((activation & 1u) != 0 || (mapping & 1u) != 0) return {};
        auto* bank = activePages.load (std::memory_order_acquire);
        if (bank != &pages && bank != &preparedPages) return {};
        const VersionBankBinding binding {bank, bank->openGeneration(), activation, mapping};
        return versionBankStillCurrent (binding) ? binding : VersionBankBinding {};
    }

    bool RuntimeV2Controller::versionBankStillCurrent (const VersionBankBinding& binding) const noexcept
    {
        return binding.bank && binding.open != 0 && (binding.activation & 1u) == 0 && (binding.mapping & 1u) == 0
            && bankRetirement.activationStamp() == binding.activation
            && mappingGeneration.load (std::memory_order_acquire) == binding.mapping
            && activePages.load (std::memory_order_acquire) == binding.bank
            && binding.bank->openGeneration() == binding.open
            && mappingGeneration.load (std::memory_order_acquire) == binding.mapping
            && bankRetirement.activationStamp() == binding.activation
            && binding.bank->openGeneration() == binding.open;
    }

    bool RuntimeV2Controller::deviceControlStillCurrent (const RuntimeDevicePageProbe& candidate,
                                                          const DeviceControlObservation& observed) const noexcept
    {
        const auto& expected = candidate.identity;
        return ready.load (std::memory_order_acquire) && deviceOwnerCurrent (expected)
            && !normalSwitchWriting.load (std::memory_order_acquire)
            && normalReturnToken.load (std::memory_order_acquire) == 0
            && latestPositionValid.load (std::memory_order_acquire) && latestPlaying.load (std::memory_order_acquire)
            && inputObservationGeneration.load (std::memory_order_acquire) == observed.input
            && versionBankStillCurrent (observed.current);
    }

    std::optional<RuntimeV2Controller::DeviceControlObservation> RuntimeV2Controller::readDeviceControlLocked (
        const RuntimeDevicePageProbe& candidate) const
    {
        const auto& expected = candidate.identity;
        if (!versionComparison || requestedConfiguration.generation != expected.configuration
            || appliedConfigurationGeneration != expected.configuration
            || requestedSelection.generation != expected.selection || currentSnapshot.selectionGeneration != expected.selection
            || appliedSelectionGeneration.load (std::memory_order_acquire) != expected.selection
            || workerSourceGeneration != expected.selection || !workerSource || !expected.previous.owner
            || workerSource.get() != &expected.previous.owner->receipt() || activePublishedSelectionKey != expected.playback
            || currentSnapshot.playbackIdentity != expected.playback || preparedWorkspace || songBankRetiringSinceMs != 0)
            return {};

        const auto observed = inputObservationGeneration.load (std::memory_order_acquire);
        if ((observed & 1u) != 0 || observed == 0) return {};
        const auto hostPosition = latestHostPosition.load (std::memory_order_acquire);
        const auto active = readVersionBankBinding();
        if (!active.bank || active.mapping != expected.mapping || active.open != expected.previous.openGeneration)
            return {};
        NormalPath path;
        if (!readNormalPath (path) || path.mapping != active.mapping || path.pages != active.bank || path.pageGeneration != active.open)
            return {};
        const auto opened = active.bank->tryOpenedPinnedSource();
        if (!opened || opened->owner != expected.previous.owner || opened->openGeneration != active.open)
            return {};
        const DeviceControlObservation view {active, path, observed, path.position (hostPosition, versionComparison)};
        if (view.sourcePosition < 0 || !deviceControlStillCurrent (candidate, view)) return {};
        return view;
    }

    std::optional<RuntimeV2Controller::DeviceStandbyStage> RuntimeV2Controller::stageDevicePagePreparation (
        const RuntimeDevicePageProbe& candidate, const PageRetirementObservation::Ticket& retired)
    {
        if ((retired.slot != 1 && retired.slot != 2) || !versionComparison) return {};
        auto& standby = retired.slot == 1 ? pages : preparedPages;
        if (!vSwap || !vSwap->worker) return {};
        auto& worker = *vSwap->worker;
        {
            const juce::ScopedTryLock state (stateLock);
            if (!state.isLocked()) return {};
            const juce::ScopedTryLock mapping (mappingWriteLock);
            if (!mapping.isLocked()) return {};
            const auto current = readDeviceControlLocked (candidate);
            if (!current || &standby == current->current.bank || !sawBankRetirementObservation (retired)
                || !worker.tryProbePrepared (candidate.ticket, candidate.identity, {current->sourcePosition, candidate.nextBlockFrames},
                                             current->path.start, current->path.end, current->path.loops))
                return {};
        }
        // Cold standby starts parked without a reader. It neither waits on a
        // decoder nor starts a thread inside the bounded ownership exchange.
        if (!worker.prepareStandbyRefill (standby, retired.openGeneration)) return {};

        const juce::ScopedTryLock state (stateLock);
        if (!state.isLocked()) return {};
        const juce::ScopedTryLock mapping (mappingWriteLock);
        if (!mapping.isLocked()) return {};
        const auto current = readDeviceControlLocked (candidate);
        if (!current || &standby == current->current.bank || !sawBankRetirementObservation (retired))
            return {};
        const auto staged = worker.tryStagePrepared (candidate.ticket, candidate.identity,
            {current->sourcePosition, candidate.nextBlockFrames}, current->path.start, current->path.end, current->path.loops,
            standby, retired.openGeneration);
        if (!staged) return {};
        // Return the inactive generation even if A/BLIND moved during staging:
        // its owner must still account for it. A later probe refuses publication.
        const auto& expected = candidate.identity;
        return DeviceStandbyStage {retired.slot, staged->openGeneration, retired.activation,
            expected.configuration, expected.selection, expected.audition, expected.normalSelection, expected.mapping,
            expected.outputGate, expected.previous.openGeneration, expected.playback, staged->deadline};
    }

    bool RuntimeV2Controller::probeStagedDevicePagePreparation (const RuntimeDevicePageProbe& candidate,
                                                               const DeviceStandbyStage& staged) const
    {
        const auto& expected = candidate.identity;
        if ((staged.slot != 1 && staged.slot != 2) || std::chrono::steady_clock::now() >= staged.deadline
            || staged.configuration != expected.configuration || staged.selection != expected.selection
            || staged.audition != expected.audition || staged.normalSelection != expected.normalSelection
            || staged.mapping != expected.mapping || staged.outputGate != expected.outputGate
            || staged.previousOpen != expected.previous.openGeneration || staged.playback != expected.playback)
            return false;
        const auto& standby = staged.slot == 1 ? pages : preparedPages;
        const juce::ScopedTryLock state (stateLock);
        if (!state.isLocked()) return false;
        const juce::ScopedTryLock mapping (mappingWriteLock);
        if (!mapping.isLocked()) return false;
        const auto current = readDeviceControlLocked (candidate);
        if (!current || &standby == current->current.bank || current->current.activation != staged.activation || !workerSource)
            return false;
        const auto host = latestHostPosition.load();
        if (candidate.nextBlockFrames != versionBlockFrames.load() || host > INT64_MAX - candidate.nextBlockFrames) return false;
        const auto following = current->path.position (host + candidate.nextBlockFrames, true);
        if (following >= current->path.start && following < current->path.end
            && !DevicePagePreparation::readyFor (standby, {following, candidate.nextBlockFrames},
                true, current->path.start, current->path.end, current->path.loops)) return false;
        return DevicePagePreparation::probeStagedVersionPages (standby, staged.open, *workerSource, candidate.identity.next,
            {current->sourcePosition, candidate.nextBlockFrames}, current->path.start, current->path.end, current->path.loops)
            && deviceControlStillCurrent (candidate, *current) && std::chrono::steady_clock::now() < staged.deadline;
    }

    void RuntimeV2Controller::applyConfiguration (const Configuration& configuration)
    {
        if (vSwap)
        {
            { const juce::ScopedLock lock (stateLock); cancelVReaderSwapLocked(); }
            if (retireVReaderSwap (vSwap->serial) != AudioPages::Retirement::released) return;
        }
        if (blind.ongoing())
            invalidateBlind();
        else
            selectA();
        removeRuntimeFiles (activeRuntimeFiles);
        activeRuntimeFiles = {};
        revokeAuditionPublication();
        clearPreparedWorkspace();
        retirePositionSearch();
        retireSourceVerification();
        clearSongPreload();
        songBankRetiringSinceMs = 0;
        pages.close(); preparedPages.close();
        activatePageBank (pages);
        aCapture.disconnect();
        { const juce::ScopedLock lock (stateLock); workspace.reset(); }  // visualBinding がメッセージスレッドから読む
        activeABinding.reset();
        activeSourceKey.clear();
        activeMappingKey.clear();
        activeContentMappingKey.clear();
        contentMappingContinuity.store (0, std::memory_order_release);
        copyCorrespondence.store (false, std::memory_order_release);
        activePublishedSelectionKey.clear();
        metricRuntime->clear(); metricSetRuntime->clear();
        workerSource.reset(); workerSourceGeneration = 0;
        sourceCache.clear();
        {
            const juce::ScopedLock mappingLock (mappingWriteLock);
            mappingGeneration.fetch_add (1, std::memory_order_acq_rel);
            cueStart.store (0, std::memory_order_relaxed);
            cueEnd.store (0, std::memory_order_relaxed);
            cueLoops.store (false, std::memory_order_relaxed);
            sampleLocked.store (false, std::memory_order_relaxed);
            bHostAnchor.store (0, std::memory_order_relaxed);
            bSourceAnchor.store (0, std::memory_order_relaxed);
            followOffset.store (0, std::memory_order_relaxed);  // 流し方（followA）は利用者の選択なので残す
            mappingGeneration.fetch_add (1, std::memory_order_release);
        }
        blindContextKey.clear();
        blindPreparationKey.clear();
        calibrationObservation.clear();
        activePresetAdoptionKey.clear();
        blind.clear();
        {
            const juce::ScopedLock lock (stateLock);
            publishedSource.reset();
            libraryPreparation.reset();
            adoptedVersions.reset();
            // Audible receipts own their original immutable context across reprepare.
            // The worker completes their journal after the confirmed A return.
            blindEventSession.reset();
            pendingRecoveryRequest.reset();
            if (pendingPresetSelectionRequest)
                presetSelectionTransport.removeExchange (*pendingPresetSelectionRequest);
            pendingPresetSelectionRequest.reset();
            pendingPresetSelectionTarget.reset();
            failedPresetSelectionTarget.reset();
            if (pendingCandidatePreparationRequest)
                candidatePreparationTransport.removeExchange (*pendingCandidatePreparationRequest);
            pendingCandidatePreparationRequest.reset();
            failedCandidatePreparationTarget.reset();
            activeEventContext = {};
            activeEventCandidate = {};
            activeEventCue = {};
            activeEventSource.reset();
            currentSnapshot.recoveryStatus.clear();
            recoveryStatusExpiresAtMs = 0;
            presetSelectionWaitingSinceMs = 0;
            presetSelectionStatusExpiresAtMs = 0;
            candidatePreparationWaitingSinceMs = 0;
            candidatePreparationStatusExpiresAtMs = 0;
        }
        libraryReceived.store (false, std::memory_order_release);
        libraryOnline.store (false, std::memory_order_release);
        appliedConfigurationGeneration = configuration.generation;
        appliedSelectionGeneration.store (0, std::memory_order_release);
        if (! configuration.identity.valid() || ! std::isfinite (configuration.sampleRate)
            || configuration.sampleRate <= 0.0
            || (configuration.channels != 1 && configuration.channels != 2))
        {
            publish ({});
            return;
        }
        activeRuntimeFiles = configuration.identity.library ? RuntimeFiles {}
            : runtimeFiles (root, configuration.identity);
        if (activeRuntimeFiles.acknowledgement.existsAsFile())
            activeRuntimeFiles.acknowledgement.deleteFile();
        Snapshot waiting;
        waiting.state = RuntimeState::waiting;
        waiting.hostSampleRateHz = static_cast<std::int64_t> (
            std::llround (configuration.sampleRate));
        publish (std::move (waiting));
    }

    void RuntimeV2Controller::serviceACapture (const Configuration& configuration)
    {
        if (enableVReaderSwap && versionComparison) serviceVReaderSwap (SwapClock::now());
        aCapture.service (
            activeABinding,
            static_cast<std::int64_t> (std::llround (configuration.sampleRate)),
            configuration.channels,
            juce::Time::currentTimeMillis(),
            versionComparison && configuration.identity.library
                ? configuration.identity.runtimeInstanceId : juce::String {});
        if (versionComparison && captureTrace.enabled.load (std::memory_order_acquire))
        {
            const auto observed = aCapture.currentAudio();
            captureTrace.publishCapture (observed ? observed->continuity : 0,
                                         observed ? static_cast<std::uint64_t> (observed->frameCount) : 0);
        }
    }

    bool RuntimeV2Controller::holdVersionBlindDuringCallbackGap (std::uint64_t heartbeat) const
    {
        if (!versionComparison || !blind.auditioning()) return false;
        const auto session = blind.activeSessionIdentity();
        if (!session.valid() || session.outputGateToken != activeOutputGateToken.load (std::memory_order_acquire)
            || !blind.snapshot().wholeSong) return false;
        if (versionBlindWaiting.load (std::memory_order_acquire))
        {
            const juce::ScopedLock lock (stateLock);
            return versionReattachIntent && versionReattachIntent->wasBlind
                && versionReattachIntent->configurationGeneration == requestedConfiguration.generation
                && versionReattachIntent->blindSession.sequence == session.sequence
                && versionReattachIntent->blindSession.outputGateToken == session.outputGateToken
                && versionReattachIntent->intent.waiting (requestedSelection.generation,
                    ReferenceVersionReattachIntent::Clock::now());
        }
        return heartbeat != 0 && outsideBlindHeartbeat.load (std::memory_order_acquire) == heartbeat
            && outsideBlindSession.load (std::memory_order_acquire) == session.sequence
            && transportHeartbeat.load (std::memory_order_acquire) == heartbeat
            && (inputObservationGeneration.load (std::memory_order_acquire) & 1u) == 0u
            && blind.matchesAuditionEpoch (auditionEpoch.load (std::memory_order_acquire));
    }

    void RuntimeV2Controller::run()
    {
        int untilPoll = 0;
        bool mediaWasAllowed = false;
        auto observedTransportHeartbeat = transportHeartbeat.load (std::memory_order_acquire);
        int missedTransportCallbacks = 0;
        ReferenceVersionReattachIntent::Clock::time_point firstMissedHeartbeat;
        lastNeededMs = juce::Time::getMillisecondCounterHiRes();
        int namedRole = 0;
        while (! threadShouldExit())
        {
            // B の役は作った後で songsOnly が立つので、役が決まり次第の名にする。
            if (const int role = versionComparison ? 1 : songsOnly.load (std::memory_order_acquire) ? 2 : 3; role != namedRole)
            { namedRole = role; ::hypha::nameThisThread (role == 1 ? "hypha-ref-v" : role == 2 ? "hypha-ref-b" : "hypha-ref-c"); }
            Configuration configuration;
            std::uint64_t selectionGeneration = 0;
            {
                const juce::ScopedLock lock (stateLock);
                configuration = requestedConfiguration;
                selectionGeneration = requestedSelection.generation;
            }
            if (configuration.generation != appliedConfigurationGeneration)
            {
                applyConfiguration (configuration);
                if (configuration.generation != appliedConfigurationGeneration) { wait (2); continue; }
                untilPoll = 0;
            }
            if (! nothingNeedsService (configuration)) lastNeededMs = juce::Time::getMillisecondCounterHiRes();
            const int quietWaitMs = quietTick (configuration, untilPoll);
            const bool mediaAllowed = initialMediaAllowed.load (std::memory_order_acquire);
            if (mediaAllowed && ! mediaWasAllowed) untilPoll = 0;
            mediaWasAllowed = mediaAllowed;
            // Race fixtures request one ordinary worker read; they never fabricate a publication.
            if (KIRIN_REFERENCE_REFRESH_FOR_TEST (this)) untilPoll = 0;
            currentPages().service();
            if (contentRefreshRequested.exchange (false, std::memory_order_acq_rel)
                && !bSelected.load (std::memory_order_acquire) && !blind.ongoing())
            {
                blind.clear(); blindPreparationKey.clear(); calibrationObservation.clear();
                retirePositionSearch();
                aCapture.disconnect(); untilPoll = 0;
            }
            KIRIN_REFERENCE_BEFORE_CAPTURE_FOR_TEST (this);
            serviceACapture (configuration);
            serviceRuntimeEvents();
            serviceDeferredAudioThreadActions();
            serviceRecoveryAcknowledgement();
            serviceLibraryRecovery();
            // 静かな間は、書き残しがあるか見直しの回だけ（知らせの file の有無を毎周期は見ない）。
            if (reportsLibraryReceived.load (std::memory_order_acquire)
                && (! quietNow || untilPoll <= 0 || ! libraryReceivedWriter.settled()))
                libraryReceivedWriter.service (juce::Time::currentTimeMillis());
            servicePresetSelectionAcknowledgement();
            serviceCandidatePreparationAcknowledgement();
            const auto currentTransportHeartbeat = transportHeartbeat.load (
                std::memory_order_acquire);
            if (! blind.auditioning())
            {
                observedTransportHeartbeat = currentTransportHeartbeat;
                missedTransportCallbacks = 0;
            }
            else if (versionComparison && !latestPlaying.load (std::memory_order_acquire))
            {
                missedTransportCallbacks = 0;
                observedTransportHeartbeat = currentTransportHeartbeat;
            }
            else if (! latestPlaying.load (std::memory_order_acquire)
                     || ! latestPositionValid.load (std::memory_order_acquire))
            {
                invalidateBlind();
                missedTransportCallbacks = 0;
            }
            else if (currentTransportHeartbeat != observedTransportHeartbeat)
            {
                observedTransportHeartbeat = currentTransportHeartbeat;
                missedTransportCallbacks = 0;
            }
            else
            {
                const auto now = ReferenceVersionReattachIntent::Clock::now();
                if (missedTransportCallbacks == 0) firstMissedHeartbeat = now;
                if (missedTransportCallbacks < workspacePolls) ++missedTransportCallbacks;
                if (missedTransportCallbacks >= workspacePolls
                    && (now - firstMissedHeartbeat >= ReferenceVersionReattachIntent::maxWait
                        || !holdVersionBlindDuringCallbackGap (currentTransportHeartbeat)))
                {
                    // A callback may have resumed while the worker checked the current trial.
                    if (transportHeartbeat.load (std::memory_order_acquire) == currentTransportHeartbeat)
                        invalidateBlind();
                    missedTransportCallbacks = 0;
                }
            }
            // 選択を替えた役がまだ鳴っている（フェード中）あいだは、古い音の準備を崩さない。
            const bool retiring = serviceSwitchRetirement();
            const bool prepared = mediaAllowed && !retiring && servicePreparedWorkspace (configuration);
            const bool fading = retiring || deferredRevokeWaiting();
            if (positionSearchJustFinished()) untilPoll = 0;
            // 音源の確かめを待つ間も Library の更新は定期に見る（鳴っている役が消えたら hash を待たずに止める）。
            if (sourceCheckSlotFreed()) untilPoll = 0;
            // 停止などで音のスレッドが止めた B・C は、定期の見直し（50 回に 1 度）を待たずに用意し直す。すぐ再生しても
            // B が遅れて戻らない。続けて外れる時も、読み直しは 5 回に 1 度まで。
            if (untilPoll <= workspacePolls - 5 && prepareAgain.exchange (false, std::memory_order_acq_rel)) untilPoll = 0;
            // A blocked source cannot start another hash on every worker tick.
            // Keep periodic refresh so a disappearing active source still withdraws.
            const bool selectionWaits = !sourceCheckBlocked && selectionGeneration != appliedSelectionGeneration
                && !verifyingSource (selectionGeneration);
            const bool sourceChecked = sourceVerification.check.valid()
                && sourceVerification.check.wait_for (std::chrono::seconds (0)) != std::future_status::timeout;
            if (! fading && !prepared && (selectionWaits || sourceChecked || untilPoll-- <= 0))
            {
                if (! quietNow) quietStamp = idleLibraryStamp (root, juce::Time::getMillisecondCounterHiRes()); // 読む前の印
                refreshWorkspace (configuration, juce::Time::currentTimeMillis());
                if (versionComparison && workspace != nullptr)
                    versionIdentifier.prepare (root, *workspace, juce::Time::currentTimeMillis());
                untilPoll = workspacePolls;
                recheckAtMs = 0.0;
                if (std::exchange (sourceRecheckSoon, false))
                {
                    untilPoll = sourceRecheckPolls;  // 静かな間も、この時刻には見直す（quietTick）
                    recheckAtMs = juce::Time::getMillisecondCounterHiRes() + untilPoll * workerPollMs;
                    sourceRecheckPolls = std::min (workspacePolls, sourceRecheckPolls * 2);
                }
            }
            if (mediaAllowed && songsOnly.load (std::memory_order_acquire)) serviceSongPreload();
            std::shared_ptr<void> metricLease;
            std::uint64_t metricLeaseTicket = 0;
            std::shared_ptr<metrics::SeriesCache> metricCache;
            bool metricOwnershipAllowed = false;
            { const juce::ScopedLock lock (stateLock);
              metricLease = metricOwnershipLease;
              metricLeaseTicket = metricOwnershipEpoch.ticket();
              metricCache = metricSeriesCache;
              metricOwnershipAllowed = !metricOwnershipManaged || static_cast<bool> (metricLease); }
            metricRuntime->setSeriesCache (std::move (metricCache));
            metricRuntime->setPublisherLease (metricLease);
            metricSetRuntime->setPublisherLease (metricLease);
            { const juce::ScopedLock lock (stateLock);
              metricOwnershipEpoch.acknowledge (metricLeaseTicket); }
            if (metricOwnershipAllowed && metricObservationEnabled.load (std::memory_order_acquire) && !versionComparison
                && libraryReceived.load (std::memory_order_acquire) && ready.load (std::memory_order_acquire)
                && workerSourceGeneration == selectionGeneration && !currentPages().sourceUnavailable()
                && std::isfinite (configuration.sampleRate) && configuration.sampleRate >= 8000.0
                && configuration.sampleRate <= 384000.0 && std::floor (configuration.sampleRate) == configuration.sampleRate)
            {
                metricRuntime->service (workerSource, static_cast<std::uint32_t> (configuration.sampleRate),
                    static_cast<std::uint32_t> (configuration.channels), selectionGeneration,
                    {static_cast<std::uint64_t> (std::max<std::int64_t> (0, cueStart.load())),
                     static_cast<std::uint64_t> (std::max<std::int64_t> (0, cueEnd.load()))});
                const auto selected = metricRuntime->snapshot();
                if (selected && selected->state == metrics::Availability::ready
                    && selected->selectionGeneration == selectionGeneration)
                {
                    metrics::SetRequest request;
                    { const juce::ScopedLock lock (stateLock);
                      request = metrics::metricSetRequest (workspace.get(), metricSetId, metricContextGeneration,
                          static_cast<std::uint32_t> (configuration.sampleRate), static_cast<std::uint32_t> (configuration.channels)); }
                    metricSetRuntime->service (request);
                }
                else if (metricSetRuntime->snapshot()) metricSetRuntime->clear();
            }
            else
            {
                if (metricRuntime->snapshot()) metricRuntime->clear();
                if (metricSetRuntime->snapshot()) metricSetRuntime->clear();
            }
            // 命令で起きた時は、用のある条件が立って元の間隔に戻る。
            wait (fading ? 2 : quietWaitMs > 0 ? quietWaitNow (quietWaitMs, workerPollMs) : workerPollMs);
        }
    }
}
