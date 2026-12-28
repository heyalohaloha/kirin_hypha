#include "ReferenceRuntimeV2Controller.h"
#include "ReferencePinnedSource.h"
#include "ReferencePeakRefresh.h"
#include "ReferenceCueMatch.h"
#include "ReferenceSourceLoudness.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace hypha::reference_audition
{
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
void observeReferenceSwitchVerification (const RuntimeV2Controller*, std::uint64_t, const RuntimeSource&, bool);
#endif
void RuntimeV2Controller::serviceVersionReattachObservation (const Configuration& configuration,
    const RequestedSelection& selection, const RuntimeWorkspaceLoadResult& loaded)
{
    {
        const juce::ScopedLock lock (stateLock);
        if (requestedConfiguration.generation != configuration.generation
            || requestedSelection.generation != selection.generation) return;
        versionPublicationFresh = loaded.workspace && loaded.rejectionCode.isEmpty()
            && (loaded.state == RuntimeWorkspaceLoadState::updated || loaded.state == RuntimeWorkspaceLoadState::unchanged);
        freshVersionPublicationHash = versionPublicationFresh ? loaded.workspace->publicationHash : juce::String {};
        const auto& held = heldSelection.facts;
        if (held.reattachAudibleGate && bSelected.load (std::memory_order_acquire)
            && reattachAudibleToken.load (std::memory_order_acquire) != *held.reattachAudibleGate
            && (!versionPublicationFresh || held.reattachPublicationHash != freshVersionPublicationHash))
        {
            auto first = firstReattachBlock.load (std::memory_order_acquire);
            if (first != 0 && first != withdrawnFirstReattach
                && firstReattachBlock.compare_exchange_strong (first, withdrawnFirstReattach, std::memory_order_acq_rel))
                selectA (false); // Withdraw an unheard block; retain the bounded held choice.
        }
    }
    noteVersionPublicationForReattach (configuration, selection, loaded);
    observeVersionMountAbsence (configuration, selection);
}

bool RuntimeV2Controller::endReattachForManualSelectionLocked (std::uint64_t generation)
{
    if (generation != requestedSelection.generation || !versionReattachIntent) return false;
    reattachNeedsManualGeneration = generation;
    if (reattachCopyCancelled) reattachCopyCancelled->store (true, std::memory_order_release);
    reattachCopyCheck = {};
    if (versionReattachIntent->wasBlind) invalidateBlind();
    versionReattachIntent.reset();
    heldSelection = {};
    heldWithdrawn.store (true, std::memory_order_release);
    return true;
}

std::optional<juce::String> RuntimeV2Controller::servicePrivateReattach (
    const RuntimeCandidate& candidate, const RuntimeSource& source, std::uint64_t generation,
    const juce::String& proofKey)
{
    if (!revision_detail::reattachNeedsPrivateCopy() || !versionComparison) return {};
    const juce::ScopedLock lock (stateLock);
    if (!versionReattachIntent) return {};
    const auto& intent = versionReattachIntent->intent;
    const auto matching = versionReattachIntent->configurationGeneration == requestedConfiguration.generation
        && requestedSelection.generation == generation
        && intent.source.sameAudio (ReferenceVersionReattachIntent::Identity::capture (requestedSelection.presetId, candidate, source));
    if (!matching) return {};
    if (!versionPublicationFresh || !workspace || workspace->manifest.revision <= intent.omissionRevision)
        return juce::String ("reference_source_revalidating");
   #if JUCE_WINDOWS
    juce::ignoreUnused (proofKey);
    // Do not enter a synchronous open or path probe during automatic device reattachment.
    endReattachForManualSelectionLocked (generation);
    return juce::String ("reference_reattach_choose_source");
   #else
    const auto copy = revision_detail::snapshotCache().prepared (source);
    const auto now = ReferenceVersionReattachIntent::Clock::now();
    if (!intent.waiting (generation, now)
        || (copy && !copy->hasPrivateCopy() && source.absolutePath == versionReattachIntent->formerPath))
    {
        endReattachForManualSelectionLocked (generation);
        return juce::String ("reference_reattach_choose_source");
    }
    if (reattachAdoptedStamp && reattachProofKey == proofKey && reattachProofDeadline == intent.expiry
        && !reattachCopyCancelled->load (std::memory_order_acquire))
    {
        using Proof = revision_detail::Service::PrivateProof;
        const auto proof = revision_detail::service().privateReattachProof (source, reattachAdoptedStamp);
        if (proof == Proof::current) return juce::String {};
        if (proof == Proof::monitoring) return juce::String ("reference_source_revalidating");
        reattachAdoptedStamp = 0; // Never resurrect an earlier verification result.
    }
    if (!reattachCopyCheck.valid() || reattachProofKey != proofKey || reattachProofDeadline != intent.expiry
        || (reattachCopyCancelled && reattachCopyCancelled->load (std::memory_order_acquire)))
    {
        if (reattachCopyCancelled) reattachCopyCancelled->store (true, std::memory_order_release);
        auto cancelled = std::make_shared<std::atomic<bool>> (false);
        auto task = std::make_shared<std::packaged_task<PrivateReattachCopy()>> (
            [receipt = source, cancelled, expiry = intent.expiry]
            {
                if (cancelled->load (std::memory_order_acquire) || ReferenceVersionReattachIntent::Clock::now() >= expiry)
                    return PrivateReattachCopy {};
                return RuntimeV2SourceRepository::preparePrivateReattachCopy (receipt, expiry, *cancelled);
            });
        reattachStartStamp = revision_detail::service().capturePrivateReattach (source);
        if (!revision_detail::service().enqueuePrivateReattach ([task] { (*task)(); }))
            return juce::String ("reference_source_revalidating");
        reattachCopyCheck = task->get_future().share();
        reattachCopyCancelled = std::move (cancelled);
        reattachAdoptedStamp = 0;
        reattachProofKey = proofKey;
        reattachProofDeadline = intent.expiry;
    }
    if (reattachCopyCheck.wait_for (std::chrono::seconds (0)) != std::future_status::ready)
        return juce::String ("reference_source_revalidating");
    try
    {
        const auto result = reattachCopyCheck.get(); // Own the error and copy before releasing the future.
        if (reattachCopyCancelled->load (std::memory_order_acquire)
            || ReferenceVersionReattachIntent::Clock::now() >= intent.expiry)
            return juce::String ("reference_source_revalidating");
        reattachCopyCheck = {}; // A verification result is consumed at most once.
        if (result.reason == "reference_reattach_choose_source")
        { endReattachForManualSelectionLocked (generation); return result.reason; }
        if (result.reason.isNotEmpty()) return result.reason;
        if (!result.snapshot || !result.snapshot->hasPrivateCopy())
        {
            endReattachForManualSelectionLocked (generation);
            return juce::String ("reference_reattach_choose_source");
        }
        reattachAdoptedStamp = RuntimeV2SourceRepository::adoptPrivateReattachCopy (
            source, result, reattachStartStamp);
        return reattachAdoptedStamp ? juce::String {} : juce::String ("reference_source_revalidating");
    }
    catch (...) { reattachCopyCheck = {}; return juce::String ("reference_source_revalidating"); }
   #endif
}

// While the real Reference surface is closed, the LU face may read the
// already-published measurements. This path never stats or opens the media.
void RuntimeV2Controller::prepareDeferredLu (const RuntimeWorkspace& workspace, const RuntimeCandidate& candidate,
    const RuntimeCue& cue, int hostChannels, std::int64_t nowMs, Snapshot& next)
{
    const auto key = workspace.publicationHash + "\n" + candidate.sourceArtifact.sha256 + "\n"
        + cue.cueId + ":" + juce::String (cue.startSample) + ":" + juce::String (cue.endSample)
        + ":" + juce::String (cue.sampleRateHz) + ":" + juce::String (hostChannels);
    if (key != deferredLuKey)
    {
        deferredLuKey = key;
        deferredLuReadout.reset();
        deferredLuRetryAtMs = 0;
    }
    if (!deferredLuReadout && nowMs >= deferredLuRetryAtMs)
    {
        deferredLuRetryAtMs = nowMs + 1000;
        const auto publication = sourceRepository.load (candidate);
        if (publication.accepted())
        {
            const auto& source = *publication.source;
            // Compressed estimates cannot be presented as verified until the worker
            // has established the decoded length.
            if (estimatedLossyFile(juce::File(source.absolutePath))) return;
            const auto cueLevel = readCueLevel (root, workspace, candidate, cue, source);
            std::optional<double> zero;
            if (cueLevel && std::isfinite (cueLevel->integratedLoudness))
                zero = cueLevel->integratedLoudness;
            else if (source.measurementSummary && measurementRepository.load (source).accepted())
                zero = source.measurementSummary->loudnessLufsI;
            if (zero && std::isfinite (*zero))
                deferredLuReadout = Snapshot::DeferredLu { *zero, playedLoudnessOffsetLu (source.audio.channels, hostChannels) };
        }
    }
    next.deferredLu = deferredLuReadout;
}

std::shared_ptr<const RuntimeSource> RuntimeV2Controller::loadVerifiedSelectionSource (
    const RuntimeCandidate& candidate, const RuntimeCue& cue, const RequestedSelection& selection, std::uint64_t configuration,
    Snapshot& next, std::int64_t nowMs)
{
        const auto currentLocked = [&] {
            return requestedConfiguration.generation == configuration
                && requestedSelection.generation == selection.generation;
        };
        {
            const juce::ScopedLock lock (stateLock);
            if (!currentLocked()) return {};
            if (reattachNeedsManualGeneration && reattachNeedsManualGeneration == selection.generation)
            {
                next.state = RuntimeState::rejected;
                next.rejectionCode = "reference_reattach_choose_source";
                publish (std::move (next));
                return {};
            }
        }
        const auto sourceLoad = sourceRepository.load (candidate);
        if (! sourceLoad.accepted())
        {
            const juce::ScopedLock lock (stateLock);
            if (!currentLocked()) return {};
            if (songsOnly.load (std::memory_order_acquire)
                && holdSelectionForSourceRetry (sourceLoad.rejectionCode, true)) return {};
            failClosedToA();
            next.state = RuntimeState::rejected;
            next.rejectionCode = sourceLoad.rejectionCode;
            publish (std::move (next));
            return {};
        }
        auto selectedSource = sourceCache.find (candidate.sourceArtifact.sha256);
        if (selectedSource == nullptr)
            if (const auto preloaded = songPreload.held.find (candidate.sourceArtifact.sha256); preloaded != songPreload.held.end())
                selectedSource = preloaded->second;
        // The retry belongs to this exact source selection AND current host
        // preparation. A new format may keep the same selected file; it must
        // not inherit an old reader's rejection or retry delay.
        const auto retryKey = candidate.sourceArtifact.sha256 + ":" + juce::String (configuration)
            + ":" + juce::String (selection.generation);
        const bool freshSelection = sourceRetryKey != retryKey;
        if (freshSelection)
        { sourceRetryKey = retryKey; sourceRetryFailure.clear(); sourceRetryAtMs = 0; sourceRetryCount = 0; }
        if (freshSelection) sourceVerifiedSelectionKey.clear();
        if (selectedSource == nullptr)
            selectedSource = sourceLoad.source;
        const auto& revision = selectedSource->revision;
        const auto proofKey = retryKey + "\n" + selectedSource->absolutePath + "\n"
            + revision.deviceId + ":" + revision.fileId + ":" + revision.sizeBytes + ":"
            + revision.modifiedTimeNs + ":" + revision.changedTimeNs + ":"
            + juce::String (selectedSource->audio.sampleRateHz) + ":" + juce::String (selectedSource->audio.channels)
            + ":" + juce::String (selectedSource->audio.totalSampleFrames);
        const auto privateProof = nowMs >= sourceRetryAtMs
            ? servicePrivateReattach (candidate, *selectedSource, selection.generation, proofKey)
            : std::optional<juce::String> {};
        if (privateProof && *privateProof == "reference_reattach_choose_source")
        {
            const juce::ScopedLock lock (stateLock);
            if (!currentLocked()) return {};
            next.state = RuntimeState::rejected;
            next.rejectionCode = *privateProof;
            publish (std::move (next));
            return {};
        }
        const bool rejectedPageSource = !versionReattachWaiting()
            && currentPages().sourceInvalidated() && workerSource
            && workerSourceGeneration == selection.generation
            && workerSource->absolutePath == selectedSource->absolutePath
            && workerSource->sourceFileSha256 == selectedSource->sourceFileSha256;
        // A reservation that has run out starts one fresh attempt. Polls before it only republish
        // the stored failure; polls after it wait for the attempt the worker holds, and the
        // worker's own failure reaches this clock as the verification reason.
        const bool freshAttempt = ! rejectedPageSource
            && (freshSelection || (sourceRetryFailure.isNotEmpty() && nowMs >= sourceRetryAtMs));
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        if (freshAttempt) observeReferenceSwitchVerification (this, selection.generation, *selectedSource, true);
       #endif
        const bool retryCopy = revision_detail::sourceCopyFailure (sourceRetryFailure);
        // Looking again at a file macOS refuses takes a moment every three seconds; the reason stays up meanwhile.
        if (freshAttempt)
        { retryingBlockedRead = !freshSelection && sourceRetryFailure == sourceReadBlocked; sourceRetryFailure.clear(); sourceRetryAtMs = 0; }
        if (sourceVerification.key != proofKey) retireSourceVerification();
        // A retained preload identifies a source, but cannot prove this selected path is readable.
        const bool monitorOnly = !rejectedPageSource && !freshAttempt && sourceRetryFailure.isEmpty()
            && hasPeakRefresh (*selectedSource, cue) && sourceVerifiedSelectionKey == proofKey && !sourceVerification.check.valid();
        const auto sourceFailure = privateProof && (privateProof->isNotEmpty() || hasPeakRefresh (*selectedSource, cue)) ? *privateProof : rejectedPageSource ? juce::String ("reference_source_changed")
            : nowMs < sourceRetryAtMs ? sourceRetryFailure : monitorOnly
            ? sourceRepository.verifySourceRevision (*selectedSource)
            : verifySourceBehindWorker (selectedSource, proofKey, selection.generation, freshAttempt && !retryCopy, cue);
        if (sourceFailure.isEmpty())
            sourceVerifiedSelectionKey = proofKey;
        else if (sourceFailure != "reference_source_revalidating")
            sourceVerifiedSelectionKey.clear();
        if (sourceFailure == "reference_source_revalidating")
        {
            // 共有の見張りと重なっただけなら、定期の見回りを待たず間隔を広げながら確かめ直す。
            sourceRecheckSoon = !sourceVerification.check.valid();
            const auto status = revision_detail::service().watch (*selectedSource)->unavailable.load (std::memory_order_acquire);
            const auto reason = sourceFailureCode (status);
            // Keep only the history of the exact reader already published for
            // this selection. The monitor still blocks its output and must
            // verify the source again before it clears a confirmed refusal.
            const bool publishedReader = ready.load (std::memory_order_acquire)
                && workerSourceGeneration == selection.generation && workerSource == selectedSource;
            if (monitorOnly && !publishedReader && status != 0 && reason != "reference_source_revalidating")
                sourceVerifiedSelectionKey.clear();
            const juce::ScopedLock lock (stateLock);
            if (!currentLocked()) return {};
            // Only while the look itself still runs. A file that opened and is being rewritten is another reason.
            if (retryingBlockedRead && !ready.load (std::memory_order_acquire)
                && (sourceVerification.check.valid() || sourceCheckBlocked
                    || revision_detail::service().stillRefused (*selectedSource))) return {};
            retryingBlockedRead = false;
            // The song just chosen is being looked at anew: that look answers the choice, not a refusal from before it.
            // Nobody was told of that one, and the song that sounds goes on until then.
            if (!holdSelectionForSourceRetry (reason.isNotEmpty() ? reason : sourceFailure, reason.isNotEmpty())
                && !ready.load (std::memory_order_acquire))
            {
                next.state = RuntimeState::waiting; next.rejectionCode = sourceFailure;
                publish (std::move (next));
            }
            return {};
        }
        if (sourceFailure.isNotEmpty())
        {
            const juce::ScopedLock lock (stateLock);
            if (!currentLocked()) return {};
            retryingBlockedRead = false;
            // Refused by macOS is an answer, not a pause: nothing that was playing comes back by itself.
            if (sourceFailure == sourceReadBlocked) cancelVersionReattach();
            const bool keepsSelection = holdSelectionForSourceRetry (sourceFailure);
            if (nowMs >= sourceRetryAtMs)
            {
                sourceRetryFailure = sourceFailure;
                // Refused by macOS: looked at again soon and cheaply, so allowing the DAW is enough to go on.
                sourceRetryAtMs = nowMs + (sourceFailure == sourceReadBlocked ? 3000
                    : keepsSelection && !revision_detail::sourceCopyFailure (sourceFailure) ? 1000
                    : std::min (60000, 5000 * (1 << std::min (sourceRetryCount++, 4))));
            }
            sourceCache.forget (candidate.sourceArtifact.sha256);
            if (sourceFailure == "reference_source_cache_full" && sourceCache.releaseUnused())
            { sourceRetryAtMs = nowMs; sourceRetryCount = 0; }
            if (keepsSelection) return {};
            bool transientReattach = false;
            if (sourceFailure == "reference_source_read_failed" && versionReattachWaiting())
            {
                const auto identity = ReferenceVersionReattachIntent::Identity::capture (selection.presetId, candidate, *selectedSource);
                transientReattach = versionReattachIntent && versionReattachIntent->intent.source.sameAudio (identity);
            }
            failClosedToA (transientReattach);
            next.state = sourceFailure == "reference_source_read_failed" || revision_detail::sourceCopyFailure (sourceFailure)
                ? RuntimeState::waiting : RuntimeState::rejected;
            next.rejectionCode = sourceFailure;
            publish (std::move (next));
            if (sourceFailure == sourceReadBlocked) markSongLocked (selectedSource.get(), selection.generation);
            return {};
        }
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        observeReferenceSwitchVerification (this, selection.generation, *selectedSource, false);
       #endif
        {
            const juce::ScopedLock lock (stateLock);
            if (!currentLocked()) return {};
            holdSelectionForSourceRetry ({});
        }
        sourceRetryFailure.clear(); sourceRetryAtMs = 0; sourceRetryCount = 0; sourceRecheckPolls = 1; retryingBlockedRead = false;
        sourceCache.remember (candidate.sourceArtifact.sha256, selectedSource);
        return selectedSource;
}
}
