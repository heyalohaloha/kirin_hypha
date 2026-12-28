#include "../HyphaHighQualitySrcKernel.h"
#include "../HyphaThreadName.h"
#include "ReferenceRuntimeV2Controller.h"
#include "ReferencePinnedSource.h"
#include "ReferencePeakRefresh.h"
#include "ReferenceRuntimeV2PlaybackIdentity.h"
#include "ReferenceTestCommitObserver.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <system_error>
#include <utility>

namespace hypha::reference_audition
{
static_assert (std::atomic<AudioPages*>::is_always_lock_free);
namespace
{
// 取り消した裏の処理の終わりは待たない（作業スレッドと、stateLock を待つ画面を止めない）。破棄のときだけ待つ。
template <typename Result>
void retireBehindWorker (std::future<Result>& running, std::vector<std::future<Result>>& retired)
{
    if (running.valid()) retired.push_back (std::move (running));
    retired.erase (std::remove_if (retired.begin(), retired.end(), [] (const auto& search)
        { return search.wait_for (std::chrono::seconds (0)) != std::future_status::timeout; }), retired.end());
}
std::int64_t outputSample (std::int64_t sample, std::int64_t from, std::int64_t to)
{ return high_quality_src::outputSample(sample,from,to); }
}

bool RuntimeV2Controller::beginSelectionPreparationLocked() noexcept
{
    pendingSourceFailureSinceMs = 0;
    pendingSourceFailureReason.clear();
    currentSnapshot.pendingSourceFailure.clear();
    if (prepareBeforeReturn.load (std::memory_order_acquire)
        && bSelected.load (std::memory_order_acquire) && ready.load (std::memory_order_acquire)
        && latestPlaying.load (std::memory_order_acquire) && !blind.ongoing())
    {
        normalSelectionGeneration.fetch_add (1, std::memory_order_acq_rel);
        return true;
    }
    revokeAfterFadeLocked();
    return false;
}

// Refused by macOS now, and confirmed. The authority is kept with the song, so the song stays looked after.
bool RuntimeV2Controller::publishedRefusedLocked() const
{
    if (watchedSource != publishedSource)
    {
        watchedSource = publishedSource;
        watchedAuthority = publishedSource ? revision_detail::service().watch (*publishedSource) : nullptr;
    }
    return watchedAuthority != nullptr && watchedAuthority->refusedNow();
}

// Whoever of this role looks first, its worker or the message thread, ends what sounds, is held or would come back by
// itself, and leaves word for the comparison, which ends what waits for this song (takeRefusal).
void RuntimeV2Controller::meetRefusal()
{
    const juce::ScopedLock lock (stateLock);
    if (!publishedRefusedLocked()) return;
    refusedChoice = currentSnapshot.selectionGeneration;
    if (!bSelected.load (std::memory_order_acquire) && !blind.ongoing() && !heldSelection.valid
        && !versionReattachWaiting() && !returningToA()) return; // also while it fades back to A
    cancelVersionReattach();
    failClosedToA();
}

// The choice whose song was refused since the last call. Taken once, also when macOS has allowed it again meanwhile.
std::optional<std::uint64_t> RuntimeV2Controller::takeRefusal()
{
    meetRefusal();
    const juce::ScopedLock lock (stateLock);
    return std::exchange (refusedChoice, {});
}

// Either look may find it out first: the worker's, which published the reason, or the monitor's, on the source
// still published. Both are read here, so neither answer is taken for an old one.
bool RuntimeV2Controller::sourceRefusedLocked() const
{
    return currentSnapshot.rejectionCode == sourceReadBlocked || publishedRefusedLocked();
}

// The last look was told so and is not confirmed yet: nothing begins, what sounds goes on.
bool RuntimeV2Controller::lookRefusedLocked() const
{
    return !publishedRefusedLocked() && watchedAuthority != nullptr
        && watchedAuthority->lookRefused.load (std::memory_order_acquire);
}

// Confirmed or only the last look: one question. Asked in two steps, a refusal that is confirmed between them is in neither.
bool RuntimeV2Controller::readRefusedLocked() const
{
    return sourceRefusedLocked() || (watchedAuthority != nullptr && watchedAuthority->mayNotBegin());
}

// Nothing begins with the published song: it is refused, the last look at it was, or somebody of the role met a refusal
// that the comparison has not taken yet. The last holds also when macOS has allowed it again since: what is starting was
// asked for before that.
bool RuntimeV2Controller::mayNotBeginLocked() const
{
    return readRefusedLocked() || (refusedChoice && *refusedChoice == currentSnapshot.selectionGeneration);
}

bool RuntimeV2Controller::startMayNotBegin()
{
    const juce::ScopedLock lock (stateLock);
    const bool refused = mayNotBeginLocked();
    if (refused) startRefused.store (true, std::memory_order_release);
    return refused;
}

bool RuntimeV2Controller::readRefused() const
{
    const juce::ScopedLock lock (stateLock);
    return readRefusedLocked();
}

bool RuntimeV2Controller::sourceRefused() const
{
    const juce::ScopedLock lock (stateLock);
    return sourceRefusedLocked();
}

// The refusal under way, or the next one: the monitor counts it only when it has seen it itself, and the worker's
// own look may have told the user before that.
RefusalMark RuntimeV2Controller::refusalMarkLocked() const
{
    RefusalMark mark { requestedSelection.generation, 0 };
    markSongLocked (publishedSource.get(), currentSnapshot.selectionGeneration);
    // The role withdraws the song when its own look is refused; the refusal the user was told of is still the same one.
    // The count of an earlier choice says nothing about this one.
    if (markedSong && markedChoice == requestedSelection.generation)
        mark.episode = markedSong->refusals.load (std::memory_order_acquire)
            + (markedSong->refusedNow() ? 0 : 1);
    return mark;
}

void RuntimeV2Controller::markSongLocked (const RuntimeSource* source, std::uint64_t choice) const
{
    if (source == nullptr) return;
    markedSong = revision_detail::service().watch (*source); markedChoice = choice;
}

RefusalMark RuntimeV2Controller::refusalMark() const
{
    const juce::ScopedLock lock (stateLock);
    return refusalMarkLocked();
}

bool RuntimeV2Controller::holdSelectionForSourceRetry (const juce::String& failure, bool confirmed)
{
    const juce::ScopedLock lock (stateLock);
    if (!prepareBeforeReturn.load (std::memory_order_acquire)
        || !bSelected.load (std::memory_order_acquire) || !ready.load (std::memory_order_acquire)
        || requestedSelection.generation == currentSnapshot.selectionGeneration
        || blind.ongoing()) return false;
    // The song that was chosen is refused: that is the answer to the choice. Nothing goes on waiting for it.
    if (failure == sourceReadBlocked) return false;
    // While the next song is awaited the song still heard is looked at too. macOS refusing that one is an
    // answer: A comes back, and allowing it again does not start it by itself. The next song stays chosen.
    if (publishedSource && sourceRepository.verifySourceRevision (*publishedSource) == sourceReadBlocked)
    {
        pendingSourceFailureSinceMs = 0; pendingSourceFailureReason.clear(); currentSnapshot.pendingSourceFailure.clear();
        cancelVersionReattach();
        failClosedToA();
        return false;
    }
    if (failure.isEmpty())
    { pendingSourceFailureSinceMs = 0; pendingSourceFailureReason.clear(); currentSnapshot.pendingSourceFailure.clear(); }
    else if (confirmed || failure != "reference_source_revalidating")
    {
        if (pendingSourceFailureSinceMs == 0) pendingSourceFailureSinceMs = juce::Time::currentTimeMillis();
        pendingSourceFailureReason = failure;
    }
    if (pendingSourceFailureSinceMs != 0
        && (confirmed || juce::Time::currentTimeMillis() - pendingSourceFailureSinceMs >= 3000))
        currentSnapshot.pendingSourceFailure = pendingSourceFailureReason;
    return true;
}

void RuntimeV2Controller::retireVersionSearch (std::future<RuntimeContentAlignment>& search)
{ retireBehindWorker (search, retiredVersionSearches); }

void RuntimeV2Controller::retireSourceVerification()
{
    retireBehindWorker (sourceVerification.check, retiredSourceVerifications);
    sourceVerification = {};
}

bool RuntimeV2Controller::verifyingSource (std::uint64_t generation) const
{
    return sourceVerification.check.valid() && sourceVerification.generation == generation
        && sourceVerification.check.wait_for (std::chrono::seconds (0)) == std::future_status::timeout;
}

juce::String RuntimeV2Controller::verifySourceBehindWorker (
    std::shared_ptr<const RuntimeSource>& source, const juce::String& key, std::uint64_t generation, bool freshAttempt, const RuntimeCue& cue)
{
    auto& running = sourceVerification;
    if (!running.check.valid())
    {
        // 走っている hash は止められない。古い押下が空くまで最後の押下だけを持ち、確かめを積み上げない。
        sourceCheckBlocked = sourceChecksInFlight() >= sourceCheckLimit;
        if (sourceCheckBlocked) return "reference_source_revalidating";
        std::shared_ptr<RuntimeSource> corrected;
        try
        {
            // Only publish the private result after the future completes.
            // No registered receipt or old persisted measurement is modified.
            if (!hasPeakRefresh (*source, cue)) corrected = std::make_shared<RuntimeSource> (*source);
            running.check = std::async (stagedSearchLaunch, [this, repository = sourceRepository, source, corrected, freshAttempt, cue]
            { ::hypha::nameThisThread ("hypha-ref-check");
                auto failure = repository.verifySourceFile (corrected ? *corrected : *source, freshAttempt);
                if (failure.isEmpty() && corrected) failure = refreshReferencePeak (corrected, cue, repository);
                notify();  // 次の周期を待たず、確かめの続きへ
                return failure;
            });
        }
        catch (const std::system_error&) { return "reference_source_revalidating"; }  // 次の周期にやり直す
        running.key = key; running.generation = generation; running.source = corrected ? std::shared_ptr<const RuntimeSource> (corrected) : source;
    }
    if (running.check.wait_for (std::chrono::seconds (0)) == std::future_status::timeout) return "reference_source_revalidating";
    juce::String failure;
    try { failure = running.check.get(); } catch (...) { failure = "reference_source_revalidating"; }
    // Carry the verified private copy across refreshes into playback preparation.
    if (failure.isEmpty()) source = running.source;
    running = {};
    return failure;
}

size_t RuntimeV2Controller::sourceChecksInFlight()
{
    std::future<juce::String> nothingToRetire;
    retireBehindWorker (nothingToRetire, retiredSourceVerifications);
    const auto running = [] (const auto& check) {
        return check.valid() && check.wait_for (std::chrono::seconds (0)) == std::future_status::timeout;
    };
    return retiredSourceVerifications.size() + size_t (running (sourceVerification.check))
        + size_t (running (songPreload.check));
}

bool RuntimeV2Controller::sourceCheckSlotFreed()
{
    if (!sourceCheckBlocked) return false;
    sourceCheckBlocked = sourceChecksInFlight() >= sourceCheckLimit;
    return !sourceCheckBlocked;
}

// 探すのは別の thread。作れなければ空を返す（作業スレッドで探さず、次の周期にやり直す）。
std::future<RuntimeContentAlignment> RuntimeV2Controller::searchAlignment (
    std::shared_ptr<const RuntimeACaptureAudio> capture, std::shared_ptr<const RuntimeSource> source,
    std::shared_ptr<const RuntimeDetailedMeasurement> measurement, std::optional<std::int64_t> expected,
    chain_trace::VersionSearch branch)
{
    const bool traced = captureTrace.enabled.load (std::memory_order_acquire);
    if (traced) captureTrace.publishSearch (branch, chain_trace::SearchState::requested);
    try
    {
        auto result = std::async (stagedSearchLaunch, [capture = std::move (capture), source = std::move (source), measurement = std::move (measurement), expected]
            { ::hypha::nameThisThread ("hypha-ref-find"); return alignReferenceContent (*capture, *source, *measurement, true, expected); });
        if (traced) captureTrace.publishSearch (branch, chain_trace::SearchState::launched);
        return result;
    }
    catch (const std::system_error&)
    {
        if (traced) captureTrace.publishSearch (branch, chain_trace::SearchState::launchFailed);
        return {};
    }
}

bool RuntimeV2Controller::releaseDiscardedBank()
{
    if (!discardedBank) return true;
    if (discardedBank != activePages.load() && discardedBank->openGeneration() == discardedOpen
        && discardedBank->tryRetireVersion (discardedOpen) == AudioPages::Retirement::busy) return false;
    discardedBank = nullptr;
    return true;
}

void RuntimeV2Controller::clearPreparedWorkspace (bool transferring)
{
    if (!transferring && preparedWorkspace && preparedWorkspace->stagedBank)
    {
        discardedBank = preparedWorkspace->stagedBank;
        discardedOpen = preparedWorkspace->stagedOpen;
    }
    if (preparedWorkspace) retireVersionSearch (preparedWorkspace->versionPosition.search);
    preparedWorkspace.reset();
    const juce::ScopedLock lock (stateLock);
    preparedReturn = {};
}

bool RuntimeV2Controller::awaitingPreparedLevel() const
{
    const juce::ScopedLock lock (stateLock);
    return preparedReturn.pending && !preparedReturn.available && preparedReturn.level != PreparedLevel::none
        && preparedReturn.generation == requestedSelection.generation && bSelected.load (std::memory_order_acquire);
}

int RuntimeV2Controller::preparedMatchWindowBlocks() const
{
    const juce::ScopedLock lock (stateLock);
    return preparedReturn.pending && preparedReturn.generation == requestedSelection.generation
        ? preparedReturn.windowBlocks : currentSnapshot.cueWindowBlocks;
}

void RuntimeV2Controller::supplyPreparedLevel (double loudness, double peak)
{
    const juce::ScopedLock lock (stateLock);
    latestLiveLevel = { loudness, peak };
    if (preparedReturn.pending && preparedReturn.generation == requestedSelection.generation)
    {
        preparedReturn.available = preparedReturn.level == PreparedLevel::none
            || (preparedReturn.level == PreparedLevel::loudness && std::isfinite (loudness))
            || (preparedReturn.level == PreparedLevel::peak && std::isfinite (peak));
        if (preparedReturn.available) notify();
    }
}

bool RuntimeV2Controller::servicePreparedWorkspace (const Configuration& configuration)
{
    if (!preparedWorkspace) return false;
    auto& prepared = *preparedWorkspace;
    std::shared_ptr<const RuntimeSource> audibleSource;
    {
        const juce::ScopedLock lock (stateLock);
        if (configuration.generation != prepared.configuration.generation
            || requestedSelection.generation != prepared.selection.generation)
        { clearPreparedWorkspace(); return false; }
        if (bSelected.load (std::memory_order_acquire)) audibleSource = publishedSource;
    }
    if (juce::Time::currentTimeMillis() < prepared.matchRetryAtMs) return true;  // 新しい曲の値を待つあいだは間隔を空ける
    // A withdrawn publication cannot gain authority by finishing an earlier preparation.
    const auto loaded = configuration.identity.library
        ? repository.refreshLibrary (workspace, catalogNeedsSongFileFacts (true))
        : repository.refresh (configuration.identity.workId, workspace);
    if (!loaded.workspace || loaded.rejectionCode.isNotEmpty()
        || loaded.workspace->publicationHash != workspace->publicationHash)
    { clearPreparedWorkspace(); return false; }
    // Keep the audible source and the requested choice while the shared monitor retries.
    // Page output independently pauses only a confirmed unavailable source.
    if (audibleSource && audibleSource != prepared.source)
        sourceRepository.verifySourceRevision (*audibleSource);
    const auto watched = revision_detail::service().watch (*prepared.source);
    auto sourceFailure = sourceRepository.verifySourceRevision (*prepared.source);
    // What this look was told stands, also when another look finds the song allowed again in the same moment.
    const bool refused = sourceFailure == sourceReadBlocked || watched->refusedNow();
    // Keep the control contract retryable. Only the pending notice takes the
    // confirmed reason; it must not revoke the source currently being auditioned.
    if (sourceFailure.isNotEmpty())
        sourceFailure = sourceFailureCode (watched->unavailable.load (std::memory_order_acquire));
    const auto reject = [&] (const char* reason)
    {
        const juce::ScopedLock lock (stateLock);
        if (requestedConfiguration.generation != prepared.configuration.generation
            || requestedSelection.generation != prepared.selection.generation)
        { clearPreparedWorkspace(); return false; }
        auto rejected = prepared.next; const auto refusedSong = prepared.source;
        rejected.state = RuntimeState::rejected; rejected.rejectionCode = reason;
        clearPreparedWorkspace(); failClosedToA(); publish (std::move (rejected));
        markSongLocked (refusedSong.get(), requestedSelection.generation); return true;
    };
    // macOS's refusal answers the choice of this song: A, with the reason. Any other failure keeps the old song going
    // until the new one can be read.
    if (refused || sourceFailure == sourceReadBlocked) return reject (sourceReadBlocked);
    holdSelectionForSourceRetry (sourceFailure, sourceFailure.isNotEmpty());
    // The last look at it was refused and that is not confirmed yet: the old song goes on, this one does not begin.
    const auto begin = watched->begin();
    if (begin == revision_detail::Authority::Begin::refused) return reject (sourceReadBlocked);
    if (sourceFailure.isNotEmpty() || begin == revision_detail::Authority::Begin::wait) return true;
    auto& staging = nextPages();
    const auto start = outputSample (prepared.cue.startSample, prepared.cue.sampleRateHz, prepared.next.hostSampleRateHz);
    const auto end = outputSample (prepared.source->effectiveCueEnd (prepared.cue.endSample, prepared.cue.sampleRateHz),
        prepared.cue.sampleRateHz, prepared.next.hostSampleRateHz);
    staging.service();
    if (staging.sourceInvalidated()) return reject ("reference_source_changed");
    // B は A へ戻らず替えるので、次の block が読む所まで（最長の block の 2 つ分）先に読み終える。
    const std::int64_t head = songsOnly.load (std::memory_order_acquire) ? 16384 : 8192;
    if (!versionComparison && !staging.readyAt (start, static_cast<int> (std::min<std::int64_t> (head, end - start)))) return true;
    if (!prepared.returnStarted && versionComparison && !stagedVersionReady (prepared, staging)) return true;
    if (!prepared.returnStarted)
    {
        const auto switched = switchAudibleSong (prepared, staging);
        if (switched == SongSwitch::refused) return reject (sourceReadBlocked);
        if (switched != SongSwitch::notAudible) return true;
        const juce::ScopedLock lock (stateLock);
        // A new Cue can require a longer A window. Keep the old C throughout
        // that preparation too; the actual new MATCH still runs after return.
        if (preparedReturn.level != PreparedLevel::none && !preparedReturn.available
            && bSelected.load (std::memory_order_acquire)) return true;
        if (requestedSelection.generation != prepared.selection.generation)
        { clearPreparedWorkspace(); return false; }
        revokeAfterFadeLocked();
        selectA();
        prepared.returnStarted = true;
        KIRIN_REFERENCE_COMMIT_FOR_TEST();
    }
    if (deferredRevokeWaiting()) return true;
    auto completed = std::move (prepared);
    retireVersionSearch (completed.versionPosition.search);
    clearPreparedWorkspace (true);
    finishWorkspaceSelection (std::move (completed));
    return true;
}

// V は鳴っている Version を保ったまま、新しい Version の位置を A の直近で確かめ、その位置の音を読み終えてから替える。
// 見つからない・合わない・範囲の外のあいだも時間で諦めず、前の Version を鳴らしたまま次の A の窓で探し直す
// （A へ戻さない。押し直しも要らない。2026-11-11）。止まった・A に戻ったなら保つ音が無いので待たない。
bool RuntimeV2Controller::stagedVersionReady (WorkspaceSelection& prepared, AudioPages& staging)
{
    auto& staged = prepared.versionPosition;
    if (!bSelected.load (std::memory_order_acquire) || !latestPlaying.load (std::memory_order_acquire)
        || !prepared.next.detailedMeasurement) return true;
    const auto continuity = aCapture.continuity();
    if (staged.capture != nullptr && staged.capture->continuity != continuity)
    { retireVersionSearch (staged.search); staged.capture.reset(); staged.match.reset(); }  // シークの後は窓がたまるまで待つ
    if (staged.search.valid())
    {
        if (staged.search.wait_for (std::chrono::seconds (0)) == std::future_status::timeout) return false;
        RuntimeContentAlignment found;
        try { found = staged.search.get(); } catch (...) { found.reason = "reference_alignment_source_unavailable"; }
        if (found.established) staged.match = std::make_shared<RuntimeContentAlignment> (std::move (found));
        else if (found.reason == "reference_alignment_busy" || found.reason == "reference_alignment_source_unavailable")
        {
            // No content comparison completed. Retry the same capture.
            staged.capture.reset();
            return false;
        }
        // A miss keeps the audible V; the next A window searches again.
    }
    if (staged.match == nullptr)
    {
        const auto capture = aCapture.currentAudio();
        if (capture == nullptr || capture->continuity != continuity || capture == staged.capture) return false;
        staged.capture = capture;
        staged.search = searchAlignment (capture, prepared.source, prepared.next.detailedMeasurement, std::nullopt, chain_trace::VersionSearch::staged);
        if (!staged.search.valid()) staged.capture.reset();
        return false;
    }
    const auto hostRate = prepared.next.hostSampleRateHz;
    const auto position = outputSample (staged.match->sourceStartSample, prepared.source->audio.sampleRateHz, hostRate)
        + latestHostPosition.load (std::memory_order_acquire) - staged.capture->startSample;
    const auto remaining = staging.lengthInSamples() - position;
    if (position < 0 || remaining <= 0) { staged.match.reset(); return false; }  // 範囲の外：前の V のまま探し直す
    staging.request (position); staging.service();
    return staging.readyAt (position, static_cast<int> (std::min<std::int64_t> (hostRate / 2, remaining)));
}


}
