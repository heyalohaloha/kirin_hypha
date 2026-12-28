#include "ReferenceRuntimeV2Controller.h"
#include "ReferencePinnedSource.h"
#include "ReferenceVersionMountProbe.h"
#if JUCE_MAC
 #include <vector>
 #include <sys/mount.h>
 #include <sys/stat.h>
#endif

namespace hypha::reference_audition
{
// 停止・シーク・ページの読み込み待ちで A に戻った選択を、準備でき次第そのまま戻す（live PRE/POST 比較と
// 同じ「選択を保ち、確かめられたら戻る」）。戻すのは同じ音（playback identity）だけで、gain は止まる前に
// 掛けていた値（追従で動いた後の値）。MATCH は測り直さない（C の固定を崩さない・窓が空でも gain が飛ばない）。
bool RuntimeV2Controller::resumeHeld (std::uint64_t selectionGeneration, const juce::String& playbackIdentity) noexcept
{ return resumeHeldResult (selectionGeneration, playbackIdentity) == StartResult::started; }
RuntimeV2Controller::StartResult RuntimeV2Controller::resumeHeldResult (
    std::uint64_t selectionGeneration, const juce::String& playbackIdentity) noexcept
{
    startRefused.store (false, std::memory_order_release);
    if (blind.ongoing() || dataOnlySelection.load (std::memory_order_acquire)) return StartResult::refused;
    if (revokeAfterFade.load (std::memory_order_acquire)) return StartResult::preparing;
    if (bSelected.load (std::memory_order_acquire)) return StartResult::stale;
    meetRefusal();
    {
        const juce::ScopedLock lock (stateLock);
        if (startMayNotBegin()) return StartResult::refused;
        if (! heldSelection.valid || playbackIdentity.isEmpty() || heldSelection.playbackIdentity != playbackIdentity
            || currentSnapshot.playbackIdentity != playbackIdentity || ! ready.load (std::memory_order_acquire)
            || normalSelectionGeneration.load (std::memory_order_acquire) != selectionGeneration)
            return StartResult::stale;
        auto prepared = heldSelection.facts;
        if (prepared.reattachDeadline && ReferenceVersionReattachIntent::Clock::now() >= *prepared.reattachDeadline)
            return StartResult::stale;
        prepared.auditionEpoch = auditionEpoch.load (std::memory_order_acquire);
        prepared.selectionGeneration = selectionGeneration;
        prepared.valid = true;
        preparedNormalSelection = prepared;
    }
    return activatePreparedB (selectionGeneration); // continues the same audition event session
}

std::uint64_t RuntimeV2Controller::requestedGeneration() const
{
    const juce::ScopedLock lock (stateLock);
    return requestedSelection.generation;
}

bool RuntimeV2Controller::hasHeldSelection() const
{
    const juce::ScopedLock lock (stateLock);
    return heldSelection.valid && (!heldSelection.facts.reattachDeadline
        || ReferenceVersionReattachIntent::Clock::now() < *heldSelection.facts.reattachDeadline);
}

juce::String RuntimeV2Controller::heldPlaybackIdentity() const
{
    const juce::ScopedLock lock (stateLock);
    return heldSelection.valid ? heldSelection.playbackIdentity : juce::String {};
}

bool RuntimeV2Controller::versionReattachWaiting() const
{
    const juce::ScopedLock lock (stateLock);
    return versionReattachIntent
        && versionReattachIntent->configurationGeneration == requestedConfiguration.generation
        && versionReattachIntent->intent.waiting (
            requestedSelection.generation, ReferenceVersionReattachIntent::Clock::now());
}

bool RuntimeV2Controller::cancelVersionReattach() noexcept
{
    const juce::ScopedLock lock (stateLock);
    const bool pending = versionReattachIntent.has_value() || heldSelection.facts.reattachDeadline.has_value()
        || preparedNormalSelection.reattachDeadline.has_value();
    if (versionReattachReads) versionReattachReads->cancelled.store (true, std::memory_order_release);
    if (reattachCopyCancelled) reattachCopyCancelled->store (true, std::memory_order_release);
    if (versionReattachIntent && revision_detail::reattachNeedsPrivateCopy()
        && versionReattachIntent->intent.selectionGeneration == requestedSelection.generation)
        reattachNeedsManualGeneration = requestedSelection.generation;
    if (!pending) return false;
    auto first = firstReattachBlock.load (std::memory_order_acquire);
    if (first != 0 && first != withdrawnFirstReattach
                && firstReattachBlock.compare_exchange_strong (first, withdrawnFirstReattach, std::memory_order_acq_rel))
        selectA (false);
    if (versionBlindWaiting.load (std::memory_order_acquire)) invalidateBlind();
    versionReattachIntent.reset();
    if (heldSelection.facts.reattachDeadline) heldSelection = {};
    if (preparedNormalSelection.reattachDeadline) preparedNormalSelection = {};
    normalSelectionGeneration.fetch_add (1, std::memory_order_acq_rel);
    heldWithdrawn.store (false, std::memory_order_release);
    return true;
}

void RuntimeV2Controller::cancelBlindReattachLocked() noexcept
{
    if (!versionReattachIntent || !versionReattachIntent->wasBlind) return;
    if (reattachCopyCancelled) reattachCopyCancelled->store (true, std::memory_order_release);
    if (versionReattachReads) versionReattachReads->cancelled.store (true, std::memory_order_release);
    versionReattachIntent.reset();
}

void RuntimeV2Controller::forgetHeldSelection()
{
    const juce::ScopedLock lock (stateLock);
    heldSelection = {};
    if (reattachCopyCancelled) reattachCopyCancelled->store (true, std::memory_order_release);
    if (versionReattachReads) versionReattachReads->cancelled.store (true, std::memory_order_release);
    versionReattachIntent.reset();
    heldWithdrawn.store (false, std::memory_order_release);
}

void RuntimeV2Controller::beginMatchLocked() noexcept
{
    ++currentSnapshot.matchAttempt;
    if (currentSnapshot.matchFailure == MatchFailure::none && ! (currentSnapshot.neededAttenuationDb < 0.0)) return;
    currentSnapshot.matchFailure = MatchFailure::none;
    currentSnapshot.neededAttenuationDb = 0.0;
    ++currentSnapshot.matchFailureSerial;
}

void RuntimeV2Controller::invalidateMatchOffer()
{
    const juce::ScopedLock lock (stateLock);
    beginMatchLocked();
}

void RuntimeV2Controller::failMatchLocked (MatchFailure reason, double neededAttenuationDb) noexcept
{
    currentSnapshot.matchFailure = reason;
    currentSnapshot.neededAttenuationDb = neededAttenuationDb;
    ++currentSnapshot.matchFailureSerial;
}

// 上限で届かない量と、A を下げて合わせる申し出（0.5 dB を超えるときだけ）。番号は申し出が出た・消えたときだけ変わり、
// 量が動くだけなら押したときの申し出は生きている（追従は毎秒ここを通る）。
void RuntimeV2Controller::noteShortfallLocked (double shortfallDb, double requiredGainDb) noexcept
{
    currentSnapshot.peakShortfallDb = shortfallDb;
    const bool offered = shortfallDb > peakShortfallToleranceDb + 1.0e-9;
    const auto failure = offered ? MatchFailure::ceilingExceeded : MatchFailure::none;
    if (failure != currentSnapshot.matchFailure) ++currentSnapshot.matchFailureSerial;
    currentSnapshot.matchFailure = failure;
    currentSnapshot.neededAttenuationDb = offered ? referenceAttenuationToMatch (requiredGainDb) : 0.0;
    if (heldSelection.valid) heldSelection.facts.requiredGainDb = requiredGainDb;  // 戻したときも同じ申し出
}

void RuntimeV2Controller::holdCurrentGainLocked() noexcept
{
    if (! heldSelection.valid) return;
    auto& facts = heldSelection.facts;
    facts.linearGain = bLinearGain.load (std::memory_order_acquire);
    facts.appliedGainDb = currentSnapshot.appliedGainDb;
    facts.aIntegratedLoudness = currentSnapshot.aIntegratedLoudness;
    facts.aMaximumTruePeakDbtp = currentSnapshot.aMaximumTruePeakDbtp;
    facts.adjustedBIntegratedLoudness = currentSnapshot.adjustedBIntegratedLoudness;
    facts.adjustedBMaximumTruePeakDbtp = currentSnapshot.adjustedBMaximumTruePeakDbtp;
    facts.loudnessDeltaBMinusA = currentSnapshot.loudnessDeltaBMinusA;
    facts.truePeakDeltaBMinusA = currentSnapshot.truePeakDeltaBMinusA;
    facts.tracking = currentSnapshot.tracking;
    facts.rangeShortfallDb = currentSnapshot.rangeShortfallDb;
    facts.peakShortfallDb = currentSnapshot.peakShortfallDb;  // 戻したときも同じ「上限で届かない量」を言う
}

void RuntimeV2Controller::noteVersionPublicationForReattach (
    const Configuration& configuration, const RequestedSelection& selection,
    const RuntimeWorkspaceLoadResult& loaded)
{
    const juce::ScopedLock lock (stateLock);
    if (selection.generation != requestedSelection.generation
        || configuration.generation != requestedConfiguration.generation) return;
    const auto now = ReferenceVersionReattachIntent::Clock::now();
    auto& previous = heldSelection.facts;
    if (previous.reattachAudibleGate
        && reattachAudibleToken.load (std::memory_order_acquire) == *previous.reattachAudibleGate)
    {
        if (preparedNormalSelection.selectionGeneration == previous.selectionGeneration
            && preparedNormalSelection.reattachDeadline == previous.reattachDeadline)
            preparedNormalSelection.reattachDeadline.reset();
        previous.reattachDeadline.reset();
        previous.reattachPublicationHash.clear();
        previous.reattachAudibleGate.reset();
    }
    if (versionReattachIntent
        && (!versionReattachIntent->intent.waiting (requestedSelection.generation, now)
            || versionReattachIntent->configurationGeneration != requestedConfiguration.generation
            || loaded.workspace == nullptr
            || (loaded.state == RuntimeWorkspaceLoadState::retainedPrevious
                && loaded.rejectionCode != "reference_library_missing")))
    {
        if (revision_detail::reattachNeedsPrivateCopy()
            && versionReattachIntent->intent.selectionGeneration == requestedSelection.generation)
            reattachNeedsManualGeneration = requestedSelection.generation;
        if (reattachCopyCancelled) reattachCopyCancelled->store (true, std::memory_order_release);
        if (versionBlindWaiting.load (std::memory_order_acquire)) invalidateBlind();
        versionReattachIntent.reset();
        heldWithdrawn.store (true, std::memory_order_release);
    }

    const bool inBlind = blind.auditioning();
    if (versionReattachIntent || !workspace || !publishedSource
        || (!inBlind && (!heldSelection.valid || blind.ongoing()))
        || appliedSelectionGeneration.load (std::memory_order_acquire) != selection.generation
        || (!inBlind && heldSelection.playbackIdentity != currentSnapshot.playbackIdentity)
        || currentSnapshot.presetId != selection.presetId
        || !referenceVersionOmittedByNewPublication (*workspace, loaded, selection.presetId))
        return;
    // The normal output ticket is independent of the requested/applied selection.
    // The last audible event carries the authoritative active candidate, not a
    // choice that the UI just requested while a different Version was sounding.
    const auto& oldCandidate = activeEventCandidate;
    if (oldCandidate.sourceIdentityKey != publishedSource->sourceIdentityKey
        || oldCandidate.candidateId != selection.presetId)
        return;
    auto identity = ReferenceVersionReattachIntent::Identity::capture (
        selection.presetId, oldCandidate, *publishedSource);
    const auto old = currentPages().tryOpenedPinnedSource();
    if (!old || old->openGeneration != currentPages().openGeneration()
        || old->owner->receipt().sourceIdentityKey != publishedSource->sourceIdentityKey)
        identity.device.clear(); // A stale manifest device is not positive remount evidence.
    else if (const auto& device = old->owner->openedDevice(); device.has_value())
        identity.device = device->revision.deviceId;
    else
        identity.device = old->owner->openedRevision().deviceId;
    if (auto intent = ReferenceVersionReattachIntent::begin (
            std::move (identity), selection.generation, loaded.workspace->manifest.revision, now))
    {
        if (!inBlind && heldSelection.facts.reattachDeadline)
        {
            intent->expiry = std::min (intent->expiry, *heldSelection.facts.reattachDeadline);
            if (!intent->waiting (selection.generation, now)) return;
        }
        if (publishedSource->absolutePath == versionMountSourcePath
            && intent->source.device == versionMountSourceDevice)
            intent->previousMount = versionMount;
        auto facts = heldSelection.facts;
        facts.auditionEpoch = 0; // No previous authorization may flow to a new reader.
        facts.valid = false;
        versionReattachIntent = SuspendedVersionSelection { std::move (*intent), facts,
            configuration.generation, heldAttenuationDb.load (std::memory_order_acquire), inBlind,
            inBlind ? blind.activeSessionIdentity() : ReferenceSessionIdentity {}, publishedSource->absolutePath };
        // Cache/receipt equality cannot authorize the previous reader again.
        versionReplacementOpened = false;
        sourceRetryKey.clear();
        sourceVerifiedSelectionKey.clear();
        retireSourceVerification();
        if (inBlind && blind.auditioning())
        {
            blindReattachAlignment.reset();
            versionBlindWaiting.store (true, std::memory_order_release);
        }
    }
}

#if JUCE_MAC
namespace
{
    std::optional<std::vector<struct statfs>> cachedMountTable()
    {
        // Snapshot only; MNT_NOWAIT does not request updates from disconnected
        // mounts. Do not interpret a failed or truncated table as disappearance.
        const auto count = ::getfsstat (nullptr, 0, MNT_NOWAIT);
        if (count <= 0 || count >= 4096) return std::nullopt;
        std::vector<struct statfs> entries (static_cast<size_t> (count) + 1);
        const auto read = ::getfsstat (entries.data(), static_cast<int> (entries.size() * sizeof (struct statfs)),
                                       MNT_NOWAIT);
        if (read <= 0 || static_cast<size_t> (read) >= entries.size()) return std::nullopt;
        entries.resize (static_cast<size_t> (read));
        return entries;
    }

    juce::String mountFileSystemId (const struct statfs& mount)
    {
        if (mount.f_fsid.val[0] == 0 && mount.f_fsid.val[1] == 0) return {};
        return juce::String (mount.f_fsid.val[0]) + ":" + juce::String (mount.f_fsid.val[1]);
    }
}
#endif

void RuntimeV2Controller::rememberVersionMount (const RuntimeSource& source)
{
#if JUCE_MAC || JUCE_WINDOWS
    const auto verified = revision_detail::snapshotFor (source);
    if (!verified->available()) return;
    const auto observedDevice = verified->revision().deviceId;
    if (versionMount.valid() && versionMountSourcePath == source.absolutePath
        && versionMountSourceDevice == observedDevice) return;
    versionMount = {};
    versionMountSourcePath = source.absolutePath;
    versionMountSourceDevice = observedDevice;
#endif
#if JUCE_MAC
    if (!source.absolutePath.startsWith ("/Volumes/")) return;
    const auto relative = source.absolutePath.substring (9);
    const auto slash = relative.indexOfChar ('/');
    if (slash <= 0) return;
    const auto path = "/Volumes/" + relative.substring (0, slash);
    const auto before = cachedMountTable();
    if (!before) return;
    for (const auto& mount : *before)
    {
        if (path != juce::String::fromUTF8 (mount.f_mntonname)) continue;
        const auto id = mountFileSystemId (mount);
        struct stat actual {};
        if (id.isEmpty() || ::lstat (path.toRawUTF8(), &actual) != 0 || !S_ISDIR (actual.st_mode)
            || juce::String (std::to_string (static_cast<std::uint64_t> (actual.st_dev)))
               != observedDevice)
            return;
        const auto after = cachedMountTable();
        if (!after) return;
        for (const auto& confirm : *after)
            if (path == juce::String::fromUTF8 (confirm.f_mntonname) && id == mountFileSystemId (confirm))
            { versionMount = { path, id }; return; }
        return;
    }
#elif JUCE_WINDOWS
    versionMount = rememberWindowsVersionMount (source.absolutePath, observedDevice);
#else
    juce::ignoreUnused (source);
#endif
}

void RuntimeV2Controller::observeVersionMountAbsence (
    const Configuration& configuration, const RequestedSelection& selection)
{
#if JUCE_MAC || JUCE_WINDOWS
    using Intent = ReferenceVersionReattachIntent;
    ReferenceMountObservation previous;
    std::int64_t omission = 0;
    {
        const juce::ScopedLock lock (stateLock);
        if (!versionReattachIntent || versionReattachIntent->configurationGeneration != configuration.generation
            || !versionReattachIntent->intent.waiting (selection.generation, Intent::Clock::now())
            || versionReattachIntent->intent.evidence != Intent::MediaEvidence::none) return;
        previous = versionReattachIntent->intent.previousMount;
        omission = versionReattachIntent->intent.omissionRevision;
    }
    if (!previous.valid()) return;
   #if JUCE_MAC
    const auto mounts = cachedMountTable();
    if (!mounts) return;
    for (const auto& mount : *mounts)
        if (previous.stillMountedAt (juce::String::fromUTF8 (mount.f_mntonname), mountFileSystemId (mount)))
            return; // A missing WAV, or a moved but still mounted volume, is not absence.
   #elif JUCE_WINDOWS
    if (!windowsVersionVolumeAbsent (previous)) return;
   #endif
    const juce::ScopedLock lock (stateLock);
    if (versionReattachIntent && requestedConfiguration.generation == configuration.generation
        && versionReattachIntent->configurationGeneration == configuration.generation
        && requestedSelection.generation == selection.generation
        && versionReattachIntent->intent.waiting (selection.generation, Intent::Clock::now())
        && versionReattachIntent->intent.omissionRevision == omission
        && versionReattachIntent->intent.evidence == Intent::MediaEvidence::none
        && versionReattachIntent->intent.previousMount.path == previous.path
        && versionReattachIntent->intent.previousMount.fsId == previous.fsId)
        versionReattachIntent->intent.evidence = Intent::MediaEvidence::physicallyUnavailable;
#else
    juce::ignoreUnused (configuration, selection);
#endif
}

void RuntimeV2Controller::observeVersionRemount (
    const Configuration& configuration, const RequestedSelection& selection, const RuntimeWorkspaceLoadResult& loaded,
    const RuntimeCandidate& candidate, const RuntimeSource& source)
{
    // Hash/reader verification can finish on a subsequent, unchanged poll.
    if (!loaded.workspace || loaded.rejectionCode.isNotEmpty()
        || (loaded.state != RuntimeWorkspaceLoadState::updated && loaded.state != RuntimeWorkspaceLoadState::unchanged))
        return;
    const auto revision = loaded.workspace->manifest.revision;
    using Intent = ReferenceVersionReattachIntent;
    const auto actual = Intent::Identity::capture (selection.presetId, candidate, source);
    {
        const juce::ScopedLock lock (stateLock);
        if (!versionReattachIntent || versionReattachIntent->intent.evidence != Intent::MediaEvidence::none
            || versionReattachIntent->configurationGeneration != configuration.generation
            || !versionReattachIntent->intent.waiting (selection.generation, Intent::Clock::now())
            || revision <= versionReattachIntent->intent.omissionRevision
            || !versionReattachIntent->intent.source.sameAudio (actual))
            return;
    }
    // Stat the current source off the audio thread. Receipt fields alone are
    // not evidence of a remount, and this step does not adopt or play audio.
    RuntimeFileRevision physical;
#if JUCE_WINDOWS
    const auto verified = revision_detail::snapshotCache().prepared (source);
    const auto monitored = revision_detail::service().readVerifiedDevice (source);
    if (!monitored) return;
    physical = monitored->revision;
    if (!verified || !verified->available() || !revision_detail::equal (physical, verified->revision())) return;
#else
    const auto verified = revision_detail::snapshotFor (source);
    if (!verified->available() || !sourceRepository.readSourceRevision (source, physical)
        || !revision_detail::equal (physical, verified->revision()))
        return;
#endif
    const juce::ScopedLock lock (stateLock);
    if (versionReattachIntent && requestedConfiguration.generation == configuration.generation
        && versionReattachIntent->configurationGeneration == configuration.generation
        && requestedSelection.generation == selection.generation
        && versionReattachIntent->intent.waiting (selection.generation, Intent::Clock::now())
        && revision > versionReattachIntent->intent.omissionRevision
        && versionReattachIntent->intent.source.sameAudio (actual)
        && physical.deviceId == actual.device
        && versionReattachIntent->intent.source.device != physical.deviceId)
    {
        versionReattachIntent->intent.evidence = Intent::MediaEvidence::remountedDevice;
        versionReattachIntent->intent.remountedDevice = physical.deviceId;
    }
}

bool RuntimeV2Controller::verifiedBlindReattach (const RuntimeCandidate& candidate,
    const RuntimeSource& source, std::int64_t revision) const
{
    const juce::ScopedLock lock (stateLock);
    if (!versionPublicationFresh || !versionReattachIntent || !versionReattachIntent->wasBlind
        || !versionBlindWaiting.load (std::memory_order_acquire)
        || versionReattachIntent->configurationGeneration != requestedConfiguration.generation) return false;
    const auto& pending = *versionReattachIntent;
    const auto actual = ReferenceVersionReattachIntent::Identity::capture (
        requestedSelection.presetId, candidate, source);
    const auto session = blind.activeSessionIdentity();
    return pending.blindSession.valid() && session.valid()
        && pending.blindSession.sequence == session.sequence
        && pending.blindSession.outputGateToken == session.outputGateToken
        && session.outputGateToken != 0
        && session.outputGateToken == activeOutputGateToken.load (std::memory_order_acquire)
        && pending.intent.mayPrepare (actual, requestedSelection.generation, revision,
                                     ReferenceVersionReattachIntent::Clock::now());
}

bool RuntimeV2Controller::verifiedNormalReattach (const RuntimeCandidate& candidate,
    const RuntimeSource& source, std::int64_t revision) const
{
    const juce::ScopedLock lock (stateLock);
    if (!versionPublicationFresh || !versionReattachIntent || versionReattachIntent->wasBlind
        || versionReattachIntent->configurationGeneration != requestedConfiguration.generation)
        return false;
    const auto actual = ReferenceVersionReattachIntent::Identity::capture (requestedSelection.presetId, candidate, source);
    return versionReattachIntent->intent.mayPrepare (actual, requestedSelection.generation, revision,
                                                    ReferenceVersionReattachIntent::Clock::now());
}

void RuntimeV2Controller::bindVerifiedReattachedVersionLocked()
{
    // Only rebind the old gain to the newly published selection; do not
    // authorize or start output. The ordinary resume path still validates
    // the current DAW position, new reader/pages, A and the output gate.
    if (!versionPublicationFresh || !versionReattachIntent || !publishedSource || dataOnlySelection.load (std::memory_order_acquire)
        || currentSnapshot.playbackIdentity.isEmpty())
        return;
    if (versionReattachIntent->wasBlind)
    {
        if (!blindReattachAlignment || *blindReattachAlignment != aCapture.continuity()
            || !latestPlaying.load (std::memory_order_acquire) || !latestPositionValid.load (std::memory_order_acquire)
            || !verifiedBlindReattach (activeEventCandidate, *publishedSource, currentSnapshot.manifestRevision))
            return;
        NormalPath path;
        if (!versionReplacementOpened || !readNormalPath (path)) return;
        const auto position = path.position (latestHostPosition.load (std::memory_order_acquire), true);
        if (position < 0 || position >= path.pages->lengthInSamples() || !path.pages->readyAt (position, 1))
            return;
        // The role still owns the checked gate for attenuated A. Replace only
        // the reader epoch, after the new bank and current alignment are in place.
        meetRefusal(); // whoever sees it ends what waits: not to be found standing when macOS allows it again
        if (!versionReattachIntent || !blind.renewAuditionEpoch (versionReattachIntent->blindSession,
                                      auditionEpoch.load (std::memory_order_acquire))) return;
        versionReattachIntent.reset(); versionBlindWaiting.store (false, std::memory_order_release);
        return;
    }
    if (blind.ongoing() || !versionReplacementOpened) return;
    const auto& pending = *versionReattachIntent;
    const auto& choice = pending.intent;
    const auto generation = requestedSelection.generation;
    if (pending.configurationGeneration != requestedConfiguration.generation
        || pending.approvedAttenuationDb != heldAttenuationDb.load (std::memory_order_acquire)
        || !choice.waiting (generation, ReferenceVersionReattachIntent::Clock::now()))
    {
        versionReattachIntent.reset();
        heldWithdrawn.store (true, std::memory_order_release);
        return;
    }
    const auto candidate = ReferenceVersionReattachIntent::Identity::capture (
        currentSnapshot.presetId, activeEventCandidate, *publishedSource);
    if (!choice.mayPrepare (candidate, generation, currentSnapshot.manifestRevision,
                            ReferenceVersionReattachIntent::Clock::now())
        || appliedSelectionGeneration.load (std::memory_order_acquire) != generation)
        return;
    auto facts = pending.facts;
    facts.reattachDeadline = choice.expiry;
    facts.reattachAudibleGate.reset();
    facts.reattachPublicationHash = freshVersionPublicationHash;
    facts.valid = true;
    heldSelection = { currentSnapshot.playbackIdentity, facts, true };
    heldWithdrawn.store (false, std::memory_order_release);
    versionReattachIntent.reset();
}
}
