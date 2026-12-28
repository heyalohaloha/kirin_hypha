#include "../HyphaHighQualitySrcKernel.h"
#include "ReferenceRuntimeV2Controller.h"
#include "ReferencePinnedSource.h"
#include "ReferenceRuntimeV2PlaybackIdentity.h"
#include "ReferenceTestCommitObserver.h"
#include <chrono>
#include <cmath>
#include <limits>
#include <thread>
#include <utility>

namespace hypha::reference_audition
{
    namespace
    {
        // The page worker takes its reader lock on every pass, for microseconds unless it decodes. A look or a
        // press in that instant read a ready Version as not ready: the V button showed PREPARING for one
        // repaint, and a press could be lost. Give the worker about 2 ms and no more: a refill stuck on a
        // slow disk must not hold the screen. Control threads only.
        class BriefReaderLock
        {
        public:
            explicit BriefReaderLock (const juce::CriticalSection& reader) noexcept : lock (reader)
            {
                const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds (2);
                while (! (held = lock.tryEnter()) && std::chrono::steady_clock::now() < until)
                    std::this_thread::yield();
            }
            ~BriefReaderLock() { if (held) lock.exit(); }
            bool isLocked() const noexcept { return held; }
        private:
            const juce::CriticalSection& lock;
            bool held = false;
            JUCE_DECLARE_NON_COPYABLE (BriefReaderLock)
        };
    }

    juce::String RuntimeV2Controller::openReattachBank (
        std::shared_ptr<const RuntimeSource> source, const Configuration& configuration)
    {
        using Window = revision_detail::DeviceReadWindow;
        using Clock = ReferenceVersionReattachIntent::Clock;
        std::shared_ptr<Window> reads;
        {
            const juce::ScopedLock lock (stateLock);
            if (!versionReattachIntent || versionReattachIntent->configurationGeneration != configuration.generation
                || !versionReattachIntent->intent.waiting (requestedSelection.generation, Clock::now()))
                return "reference_source_revalidating";
            const auto end = std::min (versionReattachIntent->intent.expiry, Clock::now() + DevicePagePreparation::maximumBudget);
            reads = std::make_shared<Window> (end);
            versionReattachReads = reads;
        }
        const auto verify = [&]() -> juce::String
        {
            const auto pinned = revision_detail::reattachNeedsPrivateCopy()
                                                ? revision_detail::PinnedSource::openPreparedPrivateCopy (source)
                                                : std::make_shared<revision_detail::PinnedSource> (source);
            if (!pinned) return "reference_reattach_choose_source";
            pinned->limitStandbyReads (reads);
            return currentPages().openPinned (pinned, sourceRepository, configuration.sampleRate,
                                              configuration.channels, true);
        };
        juce::String result;
       #if JUCE_MAC
        {
            revision_detail::DeviceIO io (source->absolutePath, reads->deadline, reads->cancelled);
            revision_detail::DeviceIO::Binding binding (io);
            result = verify();
        }
       #else
        result = verify();
       #endif
        const juce::ScopedLock lock (stateLock);
        if (versionReattachReads == reads) versionReattachReads.reset();
        if (reads->cancelled.load (std::memory_order_acquire) || Clock::now() >= reads->deadline
            || !versionReattachIntent || requestedConfiguration.generation != configuration.generation
            || !versionReattachIntent->intent.waiting (requestedSelection.generation, Clock::now()))
            return "reference_source_revalidating";
        if (result.isEmpty()) reads->adopted.store (true, std::memory_order_release);
        return result;
    }

    juce::String AudioPages::openPinned (std::shared_ptr<revision_detail::PinnedSource> pinned,
                                        const RuntimeV2SourceRepository& repository, double hostSampleRate,
                                        int hostChannels, bool approved, std::int64_t firstPosition)
    {
        if (!pinned) return "reference_source_read_failed";
        // The existing reader lock is recursive. Bind the exact owner before observing a
        // successful open from another non-RT thread; open() already uses this same lock.
        const juce::ScopedLock lock (readerLock);
        auto reason = open (pinned->receipt(), hostSampleRate, hostChannels, approved,
            [repository, pinned] (RuntimeFileRevision& revision) { return pinned->verified (repository, revision); },
            pinned->input(), [pinned] { return pinned->sameIdentity(); }, [pinned] { return pinned->wasRejected(); },
            pinned->authorityOwner(), pinned->invalidation(), pinned->initialInvalidation(),
            [pinned] { return pinned->readSucceeded(); }, firstPosition,
            pinned->openedSnapshot()->actualDecodedFrames().value_or(-1));
        if (reason.isEmpty())
        {
            const juce::ScopedLock identity (identityLock);
            decode->openedPinnedSource = std::move (pinned);
            publishedOwner = decode->openedPinnedSource;
            publishedOpen = openGeneration();
        }
        return reason;
    }

    std::optional<AudioPages::OpenedPinnedSource> AudioPages::tryOpenedPinnedSource() const
    {
        const juce::ScopedLock identity (identityLock);
        if (publishedOpen != openGeneration() || !openState.load()) return {};
        if (auto owner = publishedOwner.lock()) return OpenedPinnedSource {std::move (owner), publishedOpen};
        return {};
    }

    std::optional<AudioPages::VersionPositionView> AudioPages::inspectVersionPositionLocked (
        std::uint64_t generation, std::int64_t position) const noexcept
    {
        if (generation == 0 || generation != openGeneration() || generation != decode->openedAtGeneration
            || !decode->reader || !openState.load (std::memory_order_acquire))
            return {};
        return VersionPositionView {lengthInSamples(), sourceFailureReason(), sourceOpen(),
                                    readyAt (position, 1), hasPersistentReadFailure (position)};
    }

    std::optional<AudioPages::VersionPositionView> AudioPages::tryInspectVersionPosition (
        std::uint64_t generation, std::int64_t position) const noexcept
    {
        const BriefReaderLock lock (readerLock);
        if (!lock.isLocked()) return {};
        return inspectVersionPositionLocked (generation, position);
    }

    std::optional<AudioPages::VersionPositionView> AudioPages::tryRequestVersionPosition (
        std::uint64_t generation, std::int64_t position) noexcept
    {
        const BriefReaderLock lock (readerLock);
        if (!lock.isLocked()) return {};
        const auto view = inspectVersionPositionLocked (generation, position);
        // Generation check and write share the open/close/refill lock. A later
        // open overwrites the previous request; a stale caller cannot retarget it.
        if (view && view->sourceOpen && view->unavailableReason == 0 && position >= 0 && position < view->length)
            request (position);
        return view;
    }

    bool AudioPages::prepareClosedVersionRefill (std::uint64_t expected) noexcept
    {
        const juce::ScopedTryLock lock (readerLock);
        if (!lock.isLocked() || openGeneration() != expected || openState.load (std::memory_order_acquire)
            || decode->reader)
            return false;
        if (serviceMode == ServiceMode::manual || isThreadRunning()) return true;
        // Cold standby only. The existing JUCE refill starts parked with no
        // reader, before the transfer. The transfer itself cannot start it.
        return startThread (juce::Thread::Priority::normal);
    }

    std::optional<std::uint64_t> AudioPages::tryStageVersionPages (AudioPages& donor,
        std::uint64_t expectedDestination, std::uint64_t expectedDonor, std::int64_t position) noexcept
    {
        constexpr auto last = std::numeric_limits<std::uint64_t>::max();
        if (&donor == this || donor.serviceMode != ServiceMode::manual || expectedDestination == last
            || expectedDonor == 0 || expectedDonor == last)
            return {};
        const juce::ScopedTryLock destinationReader (readerLock);
        if (!destinationReader.isLocked() || openGeneration() != expectedDestination
            || openState.load (std::memory_order_acquire) || decode->reader
            || (serviceMode == ServiceMode::background && !isThreadRunning()))
            return {};
        const juce::ScopedTryLock sourceReader (donor.readerLock);
        if (!sourceReader.isLocked() || donor.openGeneration() != expectedDonor
            || donor.decode->openedAtGeneration != expectedDonor || !donor.decode->reader
            || !donor.decode->openedPinnedSource || !donor.sourceOpen() || donor.sourceUnavailable()
            || !donor.readyAt (position, 1))
            return {};
        const juce::ScopedTryLock destinationCue (cueLock);
        if (!destinationCue.isLocked()) return {};
        const juce::ScopedTryLock sourceCue (donor.cueLock);
        if (!sourceCue.isLocked()) return {};

        const auto frames = donor.cachedPageFrames(), channels = donor.sourceChannels.load (std::memory_order_acquire);
        const auto length = donor.lengthInSamples();
        if (frames <= 0 || channels < 1 || channels > 2 || length <= 0)
            return {};
        // No live destination cell is retired here. The regular reclaimer has
        // already made each cell empty; a renderer can only acquire ready cells.
        for (size_t i = 0; i < pageCount; ++i)
        {
            const auto& from = donor.pages[i];
            const auto fromState = from.state.load (std::memory_order_acquire);
            if (pages[i].state.load (std::memory_order_acquire) != empty || (fromState != empty && fromState != ready))
                return {};
            if (fromState == ready && (from.generation.load (std::memory_order_relaxed) != expectedDonor
                || from.start.load (std::memory_order_relaxed) < 0 || from.start.load (std::memory_order_relaxed) >= length
                || from.audio.getNumSamples() != frames || from.audio.getNumChannels() != channels
                || from.authority != donor.decode->sourceAuthority || from.invalidation != donor.decode->sourceInvalidation
                || from.initialInvalidation != donor.decode->initialSourceInvalidation))
                return {};
        }

        const auto generation = expectedDestination + 1;
        donor.openState.store (false, std::memory_order_release);
        donor.activeGeneration.store (expectedDonor + 1, std::memory_order_release);
        decode.exchange (donor.decode); // Keep displaced resources with the private donor.
        decode->openedAtGeneration = generation;
        for (size_t i = 0; i < pageCount; ++i)
        {
            auto& to = pages[i]; auto& from = donor.pages[i];
            const auto fromState = from.state.exchange (empty, std::memory_order_acq_rel);
            to.publicationSequence.fetch_add (1, std::memory_order_acq_rel);
            // AudioBuffer and HeapBlock move/swap backing allocations; none is freed here.
            std::swap (to.audio, from.audio);
            to.authority.swap (from.authority);
            std::swap (to.invalidation, from.invalidation);
            std::swap (to.initialInvalidation, from.initialInvalidation);
            to.start.store (from.start.load (std::memory_order_relaxed), std::memory_order_relaxed);
            to.generation.store (generation, std::memory_order_relaxed);
            to.publicationSequence.fetch_add (1, std::memory_order_release);
            to.state.store (fromState, std::memory_order_release);
        }
        sourceLength.store (length, std::memory_order_relaxed);
        sourceChannels.store (channels, std::memory_order_relaxed);
        fileChannels.store (donor.sourceFileChannels(), std::memory_order_relaxed);
        pageFrames.store (frames, std::memory_order_relaxed);
        pinnedCueStart = donor.pinnedCueStart;
        pinnedCueEnd = donor.pinnedCueEnd;
        pinnedCueLoops = donor.pinnedCueLoops;
        requestedPosition.store (position, std::memory_order_relaxed);
        failedPageStart.store (-1, std::memory_order_relaxed);
        requiredReadFailures.store (0, std::memory_order_relaxed);
        sourceRejected.store (false, std::memory_order_relaxed);
        sourceUnavailableState.store (0, std::memory_order_relaxed);
        readerIdentityValid.store (true, std::memory_order_relaxed);
        sourceVerified.store (true, std::memory_order_relaxed);
        const juce::ScopedLock identity (identityLock);
        publishedOwner = decode->openedPinnedSource;
        publishedOpen = generation;
        activeGeneration.store (generation, std::memory_order_release);
        openState.store (true, std::memory_order_release);
        return generation;
    }

#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
void observeReferenceSwitchPages (const RuntimeV2Controller*, std::uint64_t, const RuntimeSource&, bool);
#endif
namespace
{
std::int64_t outputSample (std::int64_t sample, std::int64_t from, std::int64_t to)
{ return high_quality_src::outputSample(sample,from,to); }
double unavailable() noexcept { return std::numeric_limits<double>::quiet_NaN(); }
}

// audible：鳴っている B を替えるときの新しい MATCH。呼ぶ側が stateLock を持ち、PCM・位置・gain を一度に渡す。
void RuntimeV2Controller::finishWorkspaceSelection (WorkspaceSelection prepared, const PreparedNormalSelection* audible)
{
    KIRIN_REFERENCE_STAGE_FOR_TEST (this, "finish_selection_enter");
    const auto& configuration = prepared.configuration;
    const auto& selection = prepared.selection;
    auto& next = prepared.next;
    const auto publishCurrent = [&] (Snapshot status)
    {
        const juce::ScopedLock lock (stateLock);
        if (requestedConfiguration.generation == configuration.generation
            && requestedSelection.generation == selection.generation)
            publish (std::move (status));
    };
    const auto* candidate = &prepared.candidate;
    const auto* cue = &prepared.cue;
    const auto selectedSource = prepared.source;
    const auto publicationKey = next.playbackIdentity;
    const auto mappedCueStart = outputSample (cue->startSample, cue->sampleRateHz, next.hostSampleRateHz);
    const auto mappedCueEnd = outputSample (selectedSource->effectiveCueEnd(cue->endSample, cue->sampleRateHz), cue->sampleRateHz, next.hostSampleRateHz);
    const auto& sourceKey = prepared.sourceKey;
    const bool waitingBlind = versionBlindWaiting.load (std::memory_order_acquire);
    const bool reattachingBlind = waitingBlind
        && verifiedBlindReattach (*candidate, *selectedSource, next.manifestRevision);
    const bool reattachingVersion = reattachingBlind
        || (versionComparison && verifiedNormalReattach (*candidate, *selectedSource, next.manifestRevision));
    if (waitingBlind && !reattachingBlind)
    {
        next.state = RuntimeState::waiting;
        next.rejectionCode = "reference_selection_unavailable";
        publishCurrent (std::move (next));
        return;
    }
    if (prepared.staged && audible == nullptr)
    {
        activatePageBank (nextPages());
        activeSourceKey = sourceKey;
    }
    if (audible == nullptr && currentPages().sourceInvalidated() && prepared.staged)
    {
        failClosedToA(); next.state = RuntimeState::rejected;
        next.rejectionCode = "reference_source_changed"; publishCurrent (std::move (next)); return;
    }
    if (audible == nullptr && (sourceKey != activeSourceKey || ! currentPages().sourceOpen()
                             || (reattachingVersion && !versionReplacementOpened)))
    {
        if (reattachingBlind) blindReattachAlignment.reset();
        revokeAuditionPublication();
        if (blind.ongoing())
        {
            if (!reattachingBlind) invalidateBlind();
        }
        else
            selectA();
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "pages_close"); currentPages().close();
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "pages_open");
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        observeReferenceSwitchPages (this, selection.generation, *selectedSource, true);
       #endif
        const auto openFailure = reattachingVersion ? openReattachBank (selectedSource, configuration)
            : currentPages().openPinned (std::make_shared<revision_detail::PinnedSource> (selectedSource),
                                        sourceRepository, configuration.sampleRate, configuration.channels, true);
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        observeReferenceSwitchPages (this, selection.generation, *selectedSource, false);
       #endif
        if (openFailure.isNotEmpty() || currentPages().sourceInvalidated())
        {
            if (openFailure == "reference_reattach_choose_source")
            {
                const juce::ScopedLock lock (stateLock);
                endReattachForManualSelectionLocked (selection.generation);
            }
            next.state = openFailure == "reference_source_revalidating" ? RuntimeState::waiting : RuntimeState::rejected;
            next.rejectionCode = openFailure.isNotEmpty() ? openFailure : "reference_source_changed";
            publishCurrent (std::move (next));
            return;
        }
        activeSourceKey = sourceKey;
        if (reattachingVersion) versionReplacementOpened = true;
    }
    next.sourceStorageNotice = revision_detail::snapshotFor (*selectedSource)->storageNotice();
    KIRIN_REFERENCE_STAGE_FOR_TEST (this, "pages_open_done"); workerSource = selectedSource;
    workerSourceGeneration = selection.generation;

    const auto cueKey = runtimeCuePlaybackIdentity (*cue);
    const auto mappingKey = sourceKey + ":" + cueKey;
    if (audible != nullptr || activeMappingKey != mappingKey)
    {
        const juce::ScopedLock mappingLock (mappingWriteLock);
        if (audible != nullptr) normalSwitchWriting.store (true, std::memory_order_release);
        mappingGeneration.fetch_add (1, std::memory_order_acq_rel);
        cueStart.store (mappedCueStart, std::memory_order_relaxed);
        cueEnd.store (mappedCueEnd, std::memory_order_relaxed);
        cueLoops.store (cue->loopEnabled, std::memory_order_relaxed);
        sampleLocked.store (candidate->sourceKind == "work_version"
                            && candidate->sourceWorkId == configuration.identity.workId,
                            std::memory_order_relaxed);
        bHostAnchor.store (latestHostPosition.load (std::memory_order_acquire),
                           std::memory_order_relaxed);
        bSourceAnchor.store (mappedCueStart, std::memory_order_relaxed);
        followOffset.store (0, std::memory_order_relaxed);  // FOLLOW A の手のずらしは曲・区間が替われば 0
        if (audible != nullptr)
        {
            activatePageBank (nextPages());
            bLinearGain.store (audible->linearGain, std::memory_order_release);
            normalSwitchSerial.fetch_add (1, std::memory_order_acq_rel);
            activeSourceKey = sourceKey;
        }
        mappingGeneration.fetch_add (1, std::memory_order_release);
        if (audible != nullptr) normalSwitchWriting.store (false, std::memory_order_release);
        activeMappingKey = mappingKey;
        activeContentMappingKey.clear();
    }
    // Cue の頭から鳴らし直す役（DAW の位置に合わせない曲）も、周回して頭へ戻るので頭のページを読んでおく。
    currentPages().setPinnedCue (mappedCueStart, mappedCueEnd,
        ! followA.load (std::memory_order_acquire) && (cue->loopEnabled || restartsAtCueStart()));
    // MATCH compares A with what is played: the opened file's channels on this track's channels.
    next.sourceLoudnessOffsetLu = currentPages().playbackLoudnessOffsetLu();
    next.sourceIntegratedLoudness = selectedSource->measurementSummary
        && selectedSource->measurementSummary->loudnessLufsI
        ? *selectedSource->measurementSummary->loudnessLufsI : unavailable();
    next.sourceMaximumTruePeakDbtp = selectedSource->measurementSummary
        && selectedSource->measurementSummary->maximumTruePeakDbtp
        ? *selectedSource->measurementSummary->maximumTruePeakDbtp : unavailable();
    KIRIN_REFERENCE_STAGE_FOR_TEST (this, "blind_preparation");
    serviceBlindPreparation (configuration, *candidate, *cue, selectedSource, next, &prepared.versionPosition);
    {
        const juce::ScopedLock lock (stateLock);
        if (requestedConfiguration.generation != configuration.generation
            || requestedSelection.generation != selection.generation) return;
        requestedSelection.presetId = next.presetId;
        requestedSelection.checkId = next.checkId;
        requestedSelection.candidateId = next.candidateId;
        requestedSelection.cueId = prepared.songEntry ? juce::String {} : next.cueId;
        activeEventContext = prepared.event;
        activeEventCandidate = *candidate; activeEventCue = *cue; activeEventSource = selectedSource;
        appliedSelectionGeneration.store (selection.generation, std::memory_order_release);
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "publish_ready"); publishReady (std::move (next), selectedSource, *cue);
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "publish_ready_done");
        activePublishedSelectionKey = publicationKey;
        if (audible != nullptr)
        {
            // 前の曲の記録は次に A が聴こえたときに閉じる（役の切替と同じ。A へは戻っていない）。
            requestAuditionReturnEvent (aAudibleConfirmations.load (std::memory_order_acquire));
            beginMatchLocked();
            applyPreparedFactsLocked (*audible);
            normalSelectionGeneration.fetch_add (1, std::memory_order_acq_rel);
            beginAuditionEventSession (bAudibleConfirmations.load (std::memory_order_acquire));
            songBankRetiringSinceMs = juce::jmax<std::int64_t> (1, juce::Time::currentTimeMillis());
        }
    }
    // This worker-owned mount cache must describe the published Version,
    // not an abandoned selection rejected by the check above.
    if (versionComparison && candidate->sourceKind == "work_version") rememberVersionMount (*selectedSource);
    // Record only a selection that passed the generation check and was
    // published. Writing outside stateLock keeps file I/O off that lock.
    KIRIN_REFERENCE_STAGE_FOR_TEST (this, "adoption_write");
    if (!configuration.identity.library && prepared.adoptionKey != activePresetAdoptionKey
        && presetAdoptionTransport.write (configuration.identity, prepared.event.manifestRevision,
            prepared.sourceTemplateArtifact, prepared.event.presetArtifact, prepared.preparedAtMs))
    {
        activePresetAdoptionKey = prepared.adoptionKey;
        KIRIN_REFERENCE_COMMIT_FOR_TEST(); // The receipt is now visible, independently of publishReady.
    }
    // The new publication can already be selected while the old reader retires.
    if (prepared.staged && audible == nullptr) nextPages().close();
    if (selectionReady && announcedSelectionGeneration != selection.generation)
    {
        announcedSelectionGeneration = selection.generation;
        selectionReady();
    }
}
}
