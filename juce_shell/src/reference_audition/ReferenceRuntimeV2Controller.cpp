#include "ReferenceRuntimeV2Controller.h"
#include "ReferencePinnedSource.h"
#include "ReferenceMetricRuntime.h"
#include "ReferenceMetricSetRuntime.h"
#include "ReferenceCopyCorrespondence.h"
#include "ReferenceTestCommitObserver.h"
#include <cmath>
#include <limits>
#include <utility>
#if JUCE_WINDOWS
 #include <windows.h>
#else
 #include <unistd.h>
#endif

namespace hypha::reference_audition
{
    namespace
    {
        std::uint32_t currentProcessId() noexcept
        {
           #if JUCE_WINDOWS
            return static_cast<std::uint32_t> (::GetCurrentProcessId());
           #else
            return static_cast<std::uint32_t> (::getpid());
           #endif
        }

        // フェード（5 ms）は次の 1〜2 ブロックで終わる。8192 フレームのブロックでも足りる長さ。
        constexpr std::uint32_t revokeFadeLimitMs = 500;
    }

    RuntimeV2Controller::RuntimeV2Controller (juce::File transportRootIn,
                                              SelectionGate selectionGateIn, bool wholeVersionComparison,
                                              LibraryReceivedWriter::Store receivedStore,
                                              std::function<void()> selectionReadyIn, bool deferInitialMedia)
        : juce::Thread ("Kirin Reference v2"),
          root (std::move (transportRootIn)),
          versionComparison (wholeVersionComparison),
          deferredReferenceMedia (deferInitialMedia),
          initialMediaAllowed (! deferInitialMedia),
          selectionGate (std::move (selectionGateIn)),
          selectionReady (std::move (selectionReadyIn)),
          repository (root),
          aBindingRepository (root),
          aCapture (root),
          sourceRepository (root),
          measurementRepository (root),
          alignmentRepository (root),
          profileRepository (root),
          presentationRepository (root),
          recoveryTransport (root),
          presetSelectionTransport (root),
          candidatePreparationTransport (root),
          presetAdoptionTransport (root),
          eventTransport (root),
          libraryReceivedWriter (root, std::move (receivedStore)),
          pages (AudioPages::ServiceMode::background, wholeVersionComparison), preparedPages (AudioPages::ServiceMode::background, wholeVersionComparison)
    {
        metricRuntime = std::make_unique<metrics::Runtime> (root);
        metricSetRuntime = std::make_unique<metrics::SetRuntime> (root);
        trackingEnabled.store (versionComparison, std::memory_order_release);  // V は追従、C は固定
        outputRetirement.start ([this] { serviceOutputRetirement(); });
        startThread (juce::Thread::Priority::low);
    }

    RuntimeV2Controller::~RuntimeV2Controller()
    {
        pages.cancelRefillForShutdown();
        preparedPages.cancelRefillForShutdown();
        KIRIN_REFERENCE_CANCEL_REFRESH_FOR_TEST (this);
        cancelVersionReattach(); // signal a bounded media read before joining its worker
        selectA();
        libraryReceivedWriter.stop(); // 通知ジョブは入力を所有し、worker と controller の停止は I/O を待たない
        signalThreadShouldExit();
        notify();
        if (! stopThread (-1))
            jassertfalse;
        metricRuntime->clear();
        metricSetRuntime->clear();
        outputRetirement.stop();
        blind.forceClearAfterAudioStopped();
        releaseActiveOutputGate();
        aCapture.disconnect();
        removeRuntimeFiles (activeRuntimeFiles);
    }

    void RuntimeV2Controller::configure (RuntimeIdentity identity, double hostSampleRate,
                                         int hostChannels)
    {
        normalFadeStep.store (static_cast<float> (1.0 / juce::jmax (1.0, hostSampleRate * 0.005)), std::memory_order_release);
        trackingRampFrames.store (static_cast<int> (juce::jmax (1.0, std::round (hostSampleRate * trackingRampSeconds))),
                                  std::memory_order_release);
        if (identity.hostProcessId == 0)
            identity.hostProcessId = currentProcessId();
        {
            const juce::ScopedLock lock (stateLock);
            const bool sameLibraryReceiver = identity.library && requestedConfiguration.identity.library
                && identity.runtimeInstanceId == requestedConfiguration.identity.runtimeInstanceId;
            requestedConfiguration.identity = std::move (identity);
            requestedConfiguration.sampleRate = hostSampleRate;
            requestedConfiguration.channels = hostChannels;
            ++requestedConfiguration.generation;
            if (! sameLibraryReceiver) requestedSelection = {};
            revokeAuditionPublication();
        }
        if (blind.ongoing())
            invalidateBlind();
        else
            selectA();
        notify();
    }

    void RuntimeV2Controller::disconnect()
    {
        configure ({}, 0.0, 0);
    }

    void RuntimeV2Controller::setMetricSeriesCache (std::shared_ptr<metrics::SeriesCache> cache)
    {
        { const juce::ScopedLock lock (stateLock); metricSeriesCache = std::move (cache); }
        notify();
    }

    void RuntimeV2Controller::setMetricOwnershipLease (std::shared_ptr<void> lease)
    {
        bool changed = false;
        { const juce::ScopedLock lock (stateLock);
          if ((changed = !metricOwnershipManaged || metricOwnershipLease != lease)) metricOwnershipEpoch.changed();
          metricOwnershipManaged = true; metricOwnershipLease = std::move (lease); }
        if (changed) notify();  // 本体が定期に同じ値を置く。起こすと静かになれない
    }

    void RuntimeV2Controller::setMetricContext (bool enabled, const juce::String& setId, std::uint64_t generation)
    {
        const juce::ScopedLock lock (stateLock);
        if (metricObservationEnabled.load() == enabled && metricSetId == setId && metricContextGeneration == generation) return;
        metricSetId = setId; metricContextGeneration = generation;
        metricObservationEnabled.store (enabled, std::memory_order_release);
        notify();
    }
    Snapshot RuntimeV2Controller::snapshot() const
    {
        const juce::ScopedLock lock (stateLock);
        auto result = currentSnapshot; result.sourceRefused = sourceRefusedLocked(); result.lookRefused = lookRefusedLocked(); result.refusalMark = refusalMarkLocked();
        result.selectionRetargeting = requestedSelection.generation != result.selectionGeneration
            || pendingPresetSelectionRequest.has_value() || pendingCandidatePreparationRequest.has_value();
        result.nativeMetrics = metricRuntime->snapshot();
        const auto unit = result.nativeMetrics ? result.nativeMetrics->series : nullptr;
        if ((metricOwnershipManaged && (!metricOwnershipLease || !metricOwnershipEpoch.current()))
            || !ready.load (std::memory_order_acquire) || !metricObservationEnabled.load (std::memory_order_acquire)
            || (result.nativeMetrics && result.nativeMetrics->selectionGeneration != requestedSelection.generation)
            || (unit && (static_cast<double> (unit->rate) != requestedConfiguration.sampleRate
                         || static_cast<int> (unit->channels) != requestedConfiguration.channels)))
            result.nativeMetrics.reset();
        if (result.nativeMetrics && result.nativeMetrics->series)
        {
            const auto set = metricSetRuntime->snapshot();
            if (set && set->membershipKey == metrics::metricSetKey (workspace.get(), metricSetId)
                && set->generation == metricContextGeneration && set->rate == result.nativeMetrics->series->rate
                && set->channels == result.nativeMetrics->series->channels)
            {
                auto combined = std::make_shared<metrics::Publication> (*result.nativeMetrics);
                combined->setKey = set->membershipKey; combined->setReason = set->reason; combined->setGeneration = set->generation;
                combined->setExpected = set->expected; combined->setCompleted = set->completed;
                combined->setComplete = set->complete;
                if (set->complete) combined->bands = set->bands;
                result.nativeMetrics = std::move (combined);
            }
        }

        const auto observationBefore = inputObservationGeneration.load (std::memory_order_acquire);
        result.libraryReceived = libraryReceived.load (std::memory_order_acquire);
        result.publicationIssue = retainedPublicationIssue;
        result.osOnline = libraryOnline.load (std::memory_order_acquire);
        result.libraryPreparation = libraryPreparation;
        result.adoptedVersions = adoptedVersions;
        const auto blindState = blind.snapshot();
        result.bSelected = bSelected.load (std::memory_order_acquire);
        result.preloadedSongs = songPreloadReady;
        result.songSwitchSettling = normalSwitchSerial.load (std::memory_order_acquire)
            != normalSwitchRetired.load (std::memory_order_acquire);
        result.transportPlaying = latestPlaying.load (std::memory_order_acquire);
        result.transportPositionValid = latestPositionValid.load (std::memory_order_acquire);
        const bool publishedReady = ready.load (std::memory_order_acquire);
        const auto versionBank = readVersionBankBinding();
        const auto mappingBefore = versionBank.bank ? versionBank.mapping : mappingGeneration.load (std::memory_order_acquire);
        const bool follows = ! versionComparison && followA.load (std::memory_order_acquire);
        const auto hostNow = latestHostPosition.load (std::memory_order_acquire);
        const auto offsetNow = followOffset.load (std::memory_order_acquire);
        const auto sourcePosition = result.transportPositionValid ? mappedSourcePosition (hostNow) : -1;
        const auto mappingAfter = mappingGeneration.load (std::memory_order_acquire);
        result.followA = follows;
        result.followOffsetSeconds = requestedConfiguration.sampleRate > 0.0
            ? static_cast<double> (offsetNow) / requestedConfiguration.sampleRate : 0.0;
        if (follows && publishedReady && sourcePosition >= 0 && mappingBefore == mappingAfter && requestedConfiguration.sampleRate > 0.0)
            result.setFollowPosition (sourcePosition, requestedConfiguration.sampleRate);
        // FOLLOW A で A の位置＋ずらしが曲の外（同じ写像で読めたときだけ。曲の長さは開いた面の長さ）。
        if (follows && publishedReady && result.transportPositionValid && sourcePosition < 0
            && (mappingBefore & 1u) == 0 && mappingBefore == mappingAfter
            && currentPages().sourceOpen() && currentPages().lengthInSamples() > 0)
            result.followOutside = static_cast<long double> (hostNow) + static_cast<long double> (offsetNow)
                >= static_cast<long double> (currentPages().lengthInSamples()) ? 1 : -1;
        // 押せば Cue の頭から鳴らし直す曲（restartCueAtPlayhead）は、今の位置が Cue の外でも「範囲外」にしない。
        const bool restarts = sourcePosition < 0 && restartsAtCueStart();
        // 鳴らす音の描き方（ReferenceRuntimeV2Realtime の loops || restart）と同じ：B・C の Cue は終わりで頭へ戻る。
        result.cueWraps = ! versionComparison && ! follows && (cueLoops.load (std::memory_order_acquire) || restartsAtCueStart());
        result.publicationReturn = publicationReturn.load (std::memory_order_acquire);
        result.auditionOutsideCue = publishedReady && ! versionComparison && ! follows
            && result.transportPositionValid && sourcePosition < 0 && ! restarts
            && (mappingBefore & 1u) == 0 && mappingBefore == mappingAfter
            && cueEnd.load (std::memory_order_acquire) > cueStart.load (std::memory_order_acquire);
        const auto pagePosition = restarts ? cueStart.load (std::memory_order_acquire) : sourcePosition;
        std::optional<AudioPages::VersionPositionView> versionPosition;
        if (versionBank.bank)
        {
            versionPosition = versionBank.bank->tryInspectVersionPosition (versionBank.open, pagePosition);
            if (!versionBankStillCurrent (versionBank)) versionPosition.reset();
        }
        const bool pageReady = result.transportPositionValid && (mappingBefore & 1u) == 0
            && mappingBefore == mappingAfter
            && (versionComparison ? versionPosition && versionPosition->ready : currentPages().readyAt (pagePosition, 1))
            && mappingAfter == mappingGeneration.load (std::memory_order_acquire);
        const auto pageFailure = versionComparison ? (versionPosition ? versionPosition->unavailableReason : 0)
                                                   : currentPages().sourceFailureReason();
        // Keep unavailable mapping, missing pages and impossible positions distinct.
        result.sourceFailureReason = sourceFailureCode (pageFailure);
        result.auditionPages = AuditionPageState::positionUnknown;
        if (publishedReady && result.transportPositionValid)
        {
            if ((versionComparison && !versionPosition) || (mappingBefore & 1u) != 0 || mappingBefore != mappingAfter
                || mappingAfter != mappingGeneration.load (std::memory_order_acquire))
                result.auditionPages = AuditionPageState::mappingUnstable;
            else if (versionComparison && sourcePosition == std::numeric_limits<std::int64_t>::min())
                result.auditionPages = AuditionPageState::positionUnknown;
            else if (pageFailure != 0)
                result.auditionPages = AuditionPageState::sourceUnavailable;
            else if (versionComparison ? (!versionPosition->sourceOpen || versionPosition->length <= 0)
                                       : (!currentPages().sourceOpen() || currentPages().lengthInSamples() <= 0))
                result.auditionPages = AuditionPageState::positionUnknown;
            else if (result.followOutside != 0)  // FOLLOW A の写像は時計だけで決まるので、曲の外は確かな理由
                result.auditionPages = AuditionPageState::outsideSource;
            else if (versionComparison && (sourcePosition < 0 || sourcePosition >= versionPosition->length))
                // 内容で確かめた写像が無い間（位置合わせ前）の位置は、版を選んだ瞬間の DAW 位置を頭に置いた推測。
                // 推測の範囲外で「範囲外」と断らず、位置合わせを待つ（1.1.53 と同じ。B-1608 の後退の直し）。
                // A stale copy map cannot prove that a position is permanently unusable.
                // In-range candidates retain the existing per-block output confirmation.
                result.auditionPages = ! blindState.eligible ? AuditionPageState::positionUnknown
                    : referenceCopyProofCurrent (versionComparison,
                        copyCorrespondence.load (std::memory_order_acquire),
                        contentMappingContinuity.load (std::memory_order_acquire), aCapture.continuity())
                        ? AuditionPageState::outsideSource : AuditionPageState::mappingUnstable;
            else
            {
                const bool failedRead = versionComparison ? versionPosition->persistentReadFailure
                                                          : currentPages().hasPersistentReadFailure (pagePosition);
                result.auditionPages = pageReady ? AuditionPageState::ready
                    : failedRead ? AuditionPageState::readFailed : AuditionPageState::waiting;
            }
        }
        if (publishedReady && result.transportPositionValid
            && (mappingAfter != mappingGeneration.load (std::memory_order_acquire)
                || (result.auditionPages == AuditionPageState::outsideSource
                    && ! referenceCopyProofCurrent (versionComparison, copyCorrespondence.load (std::memory_order_acquire),
                        contentMappingContinuity.load (std::memory_order_acquire), aCapture.continuity()))))
            result.auditionPages = AuditionPageState::mappingUnstable;
        // Refusing a position needs a complete transport/A tuple and the same map.
        // An in-range candidate retains the existing per-block output verification.
        if (versionComparison && result.auditionPages == AuditionPageState::outsideSource
            && ((observationBefore & 1u) != 0
                || mappingAfter != mappingGeneration.load (std::memory_order_acquire)
                || observationBefore != inputObservationGeneration.load (std::memory_order_acquire)))
            result.auditionPages = AuditionPageState::mappingUnstable;
        if (versionComparison && versionPosition && !versionBankStillCurrent (versionBank))
        {
            result.sourceFailureReason.clear();
            if (publishedReady && result.transportPositionValid) result.auditionPages = AuditionPageState::mappingUnstable;
        }
        result.auditionBuffered = publishedReady
            && result.auditionPages != AuditionPageState::sourceUnavailable
            && (versionComparison ? blindState.eligible && result.auditionPages == AuditionPageState::ready : blindState.eligible || pageReady);
        result.blindEligible = publishedReady && blindState.eligible
            && (blind.ongoing() || referenceCopyProofCurrent (versionComparison,
                copyCorrespondence.load (std::memory_order_acquire),
                contentMappingContinuity.load (std::memory_order_acquire), aCapture.continuity()));
        if ((versionComparison && !blindState.eligible) || result.followOutside != 0) result.auditionBuffered = false;
        if (result.bSelected && normalPageWaiting.load (std::memory_order_acquire)) result.auditionBuffered = false;
        if (!versionComparison || result.changeNotesSelectionGeneration != requestedSelection.generation
            || result.changeNotesConfigurationGeneration != requestedConfiguration.generation
            || blindState.phase != BlindPhase::inactive)
            result.changeNotes.reset();
        result.versionMediaWaiting = versionComparison && (versionReattachWaiting()
            || (heldSelection.valid && heldSelection.facts.reattachDeadline
                && (!heldSelection.facts.reattachAudibleGate
                    || reattachAudibleToken.load (std::memory_order_acquire) != *heldSelection.facts.reattachAudibleGate)
                && ReferenceVersionReattachIntent::Clock::now() < *heldSelection.facts.reattachDeadline));
        if (versionComparison && !result.selectionRetargeting && blindState.phase == BlindPhase::inactive)
        {
            const auto now = ReferenceVersionReattachIntent::Clock::now();
            if (versionReattachIntent && versionReattachIntent->intent.waiting (requestedSelection.generation, now))
            {
                result.watchVersionMedia = 1u;
                result.watchVersionRemainingMs = static_cast<uint32_t> (std::chrono::duration_cast<std::chrono::milliseconds> (versionReattachIntent->intent.expiry - now).count());
            }
            if (heldSelection.valid && heldSelection.facts.reattachDeadline && heldSelection.facts.reattachAudibleGate
                && reattachAudibleToken.load (std::memory_order_acquire) == *heldSelection.facts.reattachAudibleGate && result.bSelected)
                result.watchVersionMedia = 3u;
            else if (heldSelection.valid && heldSelection.facts.reattachDeadline && now < *heldSelection.facts.reattachDeadline && publishedReady)
            {
                result.watchVersionMedia = 2u;
                result.watchVersionRemainingMs = static_cast<uint32_t> (std::chrono::duration_cast<std::chrono::milliseconds> (*heldSelection.facts.reattachDeadline - now).count());
            }
            if (result.rejectionCode == "reference_reattach_choose_source") result.watchVersionMedia = 4u;
            if (result.rejectionCode == "reference_source_audio_mismatch") result.watchVersionContent = 2u;
            else if (publishedReady && publishedSource && publishedSource->sourceFileSha256.length() == 64
                && publishedSource->sourcePcmSha256.length() == 64 && result.sourceKind == "work_version") result.watchVersionContent = 1u;
        }
        result.blindPhase = blindState.phase; result.activeBlindStimulus = blindState.activeStimulus;
        result.pendingBlindStimulus = blindState.pendingStimulus;
        result.answeredBlindStimulus = blindState.answeredStimulus;
        const auto minimumFrames = blindState.wholeSong ? static_cast<std::uint64_t> (blindState.aSampleRateHz) * 3 : 1;
        result.blindStimulusOneHeard = blindState.stimulusOneAudibleFrames >= minimumFrames
            && blindState.stimulusOneConfirmedSwitches > 0;
        result.blindStimulusTwoHeard = blindState.stimulusTwoAudibleFrames >= minimumFrames
            && blindState.stimulusTwoConfirmedSwitches > 0;
        result.blindCalibrationGeneration = blindState.calibrationGeneration;
        result.blindLowerAApprovalRequired = result.blindEligible
            && blindState.lowerAApprovalRequired;
        result.blindRequiredAAttenuationDb = result.blindEligible || blindState.attenuationHeld
            ? blindState.requiredAAttenuationDb : 0.0;
        if (result.presetSelectionStatus.isNotEmpty()
            || result.candidatePreparationStatus.isNotEmpty())
            result.auditionBuffered = false;
        result.blindReveal = blindState.phase == BlindPhase::revealed
            ? (blindState.revealedStimulusOneSide == 1
                ? "1 = V  /  2 = A" : "1 = A  /  2 = V")
            : juce::String {};
        result.blindStimulusOneIsComparison = blindState.phase == BlindPhase::revealed
            && blindState.revealedStimulusOneSide == 1;
        return result;
    }

    void RuntimeV2Controller::publish (Snapshot next)
    {
        const juce::ScopedLock lock (stateLock);
        publishedSource.reset();
        publishLocked (std::move (next));
        KIRIN_REFERENCE_COMMIT_FOR_TEST();
    }

    void RuntimeV2Controller::refreshReattachPublicationLocked (const Snapshot& next, const RuntimeSource& source)
    {
        auto& facts = heldSelection.facts;
        if (!heldSelection.valid || !facts.reattachDeadline || !versionPublicationFresh
            || freshVersionPublicationHash.isEmpty() || heldSelection.playbackIdentity != next.playbackIdentity
            || next.presetId != requestedSelection.presetId
            || appliedSelectionGeneration.load (std::memory_order_acquire) != requestedSelection.generation)
            return;
        const auto pinned = currentPages().tryOpenedPinnedSource();
        if (!pinned || pinned->openGeneration != currentPages().openGeneration()
            || currentPages().sourceInvalidated()
            || pinned->owner->receipt().sourceIdentityKey != source.sourceIdentityKey
            || pinned->owner->receipt().absolutePath != source.absolutePath
            || pinned->owner->receipt().sourceFileSha256 != source.sourceFileSha256
            || pinned->owner->receipt().sourcePcmSha256 != source.sourcePcmSha256)
            return;
        facts.reattachPublicationHash = freshVersionPublicationHash;
        if (preparedNormalSelection.reattachDeadline == facts.reattachDeadline)
            preparedNormalSelection.reattachPublicationHash = freshVersionPublicationHash;
    }

    void RuntimeV2Controller::publishReady (
        Snapshot next, std::shared_ptr<const RuntimeSource> source, const RuntimeCue& cue)
    {
        const juce::ScopedLock lock (stateLock);
        visualSourceCueStart = cue.startSample;
        visualSourceCueEnd = source ? source->effectiveCueEnd (cue.endSample, cue.sampleRateHz) : cue.endSample;
        if (versionComparison && source) refreshReattachPublicationLocked (next, *source);
        publishedSource = std::move (source);
        publishLocked (std::move (next));
        ready.store (true, std::memory_order_release);
        if (versionComparison) bindVerifiedReattachedVersionLocked();
        KIRIN_REFERENCE_COMMIT_FOR_TEST();
    }

    void RuntimeV2Controller::revokeAuditionPublication() noexcept
    {
        revokeAfterFade.store (false, std::memory_order_release);
        ready.store (false, std::memory_order_release);
        normalPageWaiting.store (false, std::memory_order_release);
        auditionEpoch.fetch_add (1, std::memory_order_acq_rel);
        normalSelectionGeneration.fetch_add (1, std::memory_order_acq_rel);
    }

    void RuntimeV2Controller::revokeAfterFadeLocked() noexcept
    {
        if (! normalAudible.load (std::memory_order_acquire) || ! ready.load (std::memory_order_acquire)
            || ! latestPlaying.load (std::memory_order_acquire) || blind.ongoing())
        {
            revokeAuditionPublication();
            return;
        }
        // 待っているあいだに古い音を選び直させない（selectB・resumeHeld は待ちの間は断る）。
        normalSelectionGeneration.fetch_add (1, std::memory_order_acq_rel);
        revokeFadeStartedMs.store (juce::Time::getMillisecondCounter(), std::memory_order_release);
        revokeAfterFade.store (true, std::memory_order_release);
    }

    bool RuntimeV2Controller::deferredRevokeWaiting() noexcept
    {
        if (! revokeAfterFade.load (std::memory_order_acquire)) return false;
        const auto elapsed = juce::Time::getMillisecondCounter() - revokeFadeStartedMs.load (std::memory_order_acquire);
        if (normalAudible.load (std::memory_order_acquire) && elapsed < revokeFadeLimitMs) return true;
        const juce::ScopedLock lock (stateLock);
        if (revokeAfterFade.load (std::memory_order_acquire)) revokeAuditionPublication();
        return false;
    }

    std::uint64_t RuntimeV2Controller::acquireOutputGate() noexcept
    {
        const juce::ScopedLock lock (outputGateLock);
        if (dataOnlySelection.load (std::memory_order_acquire) || formatHeld.load (std::memory_order_acquire)) return 0;
        const bool retained = activeOutputGateToken.load (std::memory_order_acquire) != 0;
        if (retained && (bSelected.load (std::memory_order_acquire) || blind.ongoing())) return 0;
        auto token = nextOutputGateToken.fetch_add (1, std::memory_order_acq_rel);
        while (token == 0 || token == withdrawnFirstReattach)
            token = nextOutputGateToken.fetch_add (1, std::memory_order_acq_rel);
        if (!retained && selectionGate && ! selectionGate (true))
            return 0;
        activeOutputGateToken.store (token, std::memory_order_release);
        return token;
    }

    void RuntimeV2Controller::releaseOutputGate (std::uint64_t token) noexcept
    {
        if (token == 0)
            return;
        const juce::ScopedLock lock (outputGateLock);
        if (activeOutputGateToken.load (std::memory_order_acquire) != token)
            return;
        activeOutputGateToken.store (0, std::memory_order_release);
        if (selectionGate)
            selectionGate (false);
        KIRIN_REFERENCE_COMMIT_FOR_TEST();
    }

    void RuntimeV2Controller::releaseActiveOutputGate() noexcept
    {
        releaseOutputGate (activeOutputGateToken.load (std::memory_order_acquire));
    }

    void RuntimeV2Controller::publishLocked (Snapshot next)
    {
        next.matchAttempt = currentSnapshot.matchAttempt;
        next.matchFailureSerial = currentSnapshot.matchFailureSerial;
        if (next.playbackIdentity.isNotEmpty() && next.playbackIdentity == currentSnapshot.playbackIdentity)
        {
            next.matchFailure = currentSnapshot.matchFailure;
            next.neededAttenuationDb = currentSnapshot.neededAttenuationDb;  // 上限超えの承認の下げ幅も一緒に残す
        }
        else if (currentSnapshot.matchFailure != MatchFailure::none || currentSnapshot.neededAttenuationDb < 0.0)
            ++next.matchFailureSerial;  // 別の音になって失敗が消えた
        next.migratedVersionChoice = legacyVersionChoice;
        next.selectionGeneration = appliedSelectionGeneration.load (std::memory_order_acquire);
        if (next.rejectionCode == sourceReadBlocked) refusedChoice = requestedSelection.generation; // the answer to that choice
        next.bSelected = bSelected.load (std::memory_order_acquire);
        if (next.bSelected || blind.ongoing())
        {
            next.appliedGainDb = currentSnapshot.appliedGainDb;
            next.gainLimited = currentSnapshot.gainLimited;
            next.peakShortfallDb = currentSnapshot.peakShortfallDb;
            next.rangeShortfallDb = currentSnapshot.rangeShortfallDb;
            next.comparisonFallbackOriginal = currentSnapshot.comparisonFallbackOriginal;
            next.aIntegratedLoudness = currentSnapshot.aIntegratedLoudness;
            next.aMaximumTruePeakDbtp = currentSnapshot.aMaximumTruePeakDbtp;
            next.adjustedBIntegratedLoudness = currentSnapshot.adjustedBIntegratedLoudness;
            next.adjustedBMaximumTruePeakDbtp = currentSnapshot.adjustedBMaximumTruePeakDbtp;
            next.loudnessDeltaBMinusA = currentSnapshot.loudnessDeltaBMinusA;
            next.truePeakDeltaBMinusA = currentSnapshot.truePeakDeltaBMinusA;
            next.tracking = currentSnapshot.tracking;
        }
        if (currentSnapshot.recoveryStatus.isNotEmpty())
            next.recoveryStatus = currentSnapshot.recoveryStatus;
        if (currentSnapshot.presetSelectionStatus.isNotEmpty())
        {
            next.presetSelectionStatus = currentSnapshot.presetSelectionStatus;
            next.presetSelectionAction = currentSnapshot.presetSelectionAction;
            next.presetSelectionTargetId = currentSnapshot.presetSelectionTargetId;
        }
        if (currentSnapshot.candidatePreparationStatus.isNotEmpty())
        {
            next.candidatePreparationStatus = currentSnapshot.candidatePreparationStatus;
            next.candidatePreparationAction = currentSnapshot.candidatePreparationAction;
            next.candidatePreparationTargetId = currentSnapshot.candidatePreparationTargetId;
        }
        currentSnapshot = std::move (next);
    }


}
