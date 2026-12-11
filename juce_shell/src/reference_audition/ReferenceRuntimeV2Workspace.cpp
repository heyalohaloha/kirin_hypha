#include "ReferenceRuntimeV2Controller.h"
#include "ReferencePinnedSource.h"
#include "ReferenceCueMatch.h"
#include "ReferenceLibraryLegacyChoice.h"
#include "ReferenceRuntimeV2PlaybackIdentity.h"
#include "ReferenceRuntimePresetOptions.h"
#include "ReferenceTestCommitObserver.h"
#include "ReferenceChangeNotesReader.h"
#include <cmath>
namespace hypha::reference_audition
{
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
void observeReferenceSwitchPages (const RuntimeV2Controller*, std::uint64_t, const RuntimeSource&, bool);
#endif
    namespace
    {
        const RuntimePreset* findPreset (const RuntimeWorkspace& workspace,
                                         const juce::String& id)
        {
            for (const auto& preset : workspace.presets)
                if (preset.sourcePresetArtifact.presetId == id)
                    return &preset;
            return nullptr;
        }
        void appendPresetOptions (Snapshot& snapshot, const RuntimeWorkspace& workspace, int trackChannels)
        {
            appendRuntimePresetOptions (snapshot, workspace, trackChannels);
        }
        const RuntimeCheck* findCheck (const RuntimePreset& preset, const juce::String& id)
        {
            for (const auto& check : preset.checks)
                if (check.checkId == id)
                    return &check;
            return nullptr;
        }
        const RuntimeCandidate* findCandidate (const RuntimeCheck& check, const juce::String& id)
        {
            for (const auto& candidate : check.candidates)
                if (candidate.prepared && (id.isEmpty() || candidate.candidateId == id))
                    return &candidate;
            return nullptr;
        }
        const RuntimeCue* findCue (const RuntimeCandidate& candidate, const juce::String& id)
        {
            for (const auto& cue : candidate.cues)
                if (cue.cueId == id)
                    return &cue;
            return nullptr;
        }
        // V は Cue に関わらず曲全体を鳴らす。
        RuntimeCue wholeVersionCue (const RuntimeCue& cue, const RuntimeSource& source)
        {
            auto whole = cue;
            whole.startSample = 0;
            whole.endSample = source.audio.totalSampleFrames;
            whole.sampleRateHz = source.audio.sampleRateHz;
            whole.loopEnabled = false;
            whole.label = "Full song";
            return whole;
        }
        // 0：同じ音を鳴らし続けられる。1：区間（Cue）か音源が変わった。2：曲・Check・区間が公開から無くなった。
        int audibleSelectionChange (const RuntimeWorkspace& publication, const Snapshot& audible,
                                    RuntimeV2SourceRepository& sources, int channels, bool wholeVersion)
        {
            const auto* preset = findPreset (publication, audible.presetId);
            const auto* check = preset ? findCheck (*preset, audible.checkId) : nullptr;
            const auto* candidate = check ? findCandidate (*check, audible.candidateId) : nullptr;
            const auto* cue = candidate ? findCue (*candidate, audible.cueId) : nullptr;
            if (!cue) return 2;
            const auto source = sources.load (*candidate);
            if (!source.accepted()) return 1;
            const auto whole = wholeVersion && candidate->sourceKind == "work_version"
                ? wholeVersionCue (*cue, *source.source) : *cue;
            auto key = runtimeSelectionPlaybackIdentity (*preset, *check, *candidate, whole,
                publication.library ? runtimeSourceAudioIdentity (*source.source) : juce::String {});
            appendPlaybackIdentity (key, juce::String (audible.hostSampleRateHz));
            appendPlaybackIdentity (key, juce::String (channels));
            return key == audible.playbackIdentity ? 0 : 1;
        }
        std::int64_t outputSample (std::int64_t sourceSample, std::int64_t sourceRate,
                                   std::int64_t outputRate)
        {
            if (sourceRate <= 0 || outputRate <= 0)
                return 0;
            return static_cast<std::int64_t> (std::llround (
                static_cast<long double> (sourceSample) * outputRate / sourceRate));
        }
    }
    void RuntimeV2Controller::refreshWorkspace (const Configuration& configuration,
                                                std::int64_t nowMs)
    {
        if (! configuration.identity.valid())
            return;
        if (servicePreparedWorkspace (configuration)) return;
        if (! configuration.identity.library) writeCapability (root, configuration.identity, nowMs);
        const bool online = configuration.identity.library && repository.libraryOnline (nowMs);
        {
            auto preparation = configuration.identity.library ? repository.libraryPreparation (nowMs) : nullptr;
            auto adopted = configuration.identity.library && versionComparison ? repository.adoptedVersions() : nullptr;
            const juce::ScopedLock lock (stateLock);
            if (requestedConfiguration.generation != configuration.generation) return;
            libraryOnline.store (online, std::memory_order_release);
            libraryPreparation = std::move (preparation); adoptedVersions = std::move (adopted);
        }
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "authority_load"); activeABinding = aBindingRepository.loadCurrent (configuration.identity);
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "authority_load_done");
        RequestedSelection selection;
        { const juce::ScopedLock lock (stateLock); selection = requestedSelection; }
        serviceACapture (configuration);
        const auto loaded = configuration.identity.library ? repository.refreshLibrary (workspace)
            : repository.refresh (configuration.identity.workId, workspace);
        if (versionComparison) serviceVersionReattachObservation (configuration, selection, loaded);
        if (loaded.workspace == nullptr || loaded.rejectionCode == "reference_library_rejected"
            || loaded.rejectionCode == "reference_manifest_rejected")
        {
            const juce::ScopedLock lock (stateLock);
            if (requestedConfiguration.generation != configuration.generation
                || requestedSelection.generation != selection.generation) return;
            failClosedToA();
            Snapshot next;
            if (loaded.workspace != nullptr)
            {
                // Only catalog presentation survives rejection; measured readiness and playback authority end.
                const auto& previous = currentSnapshot;
                next.presets = previous.presets; next.checks = previous.checks;
                next.candidates = previous.candidates; next.cues = previous.cues;
                next.versions = previous.versions; next.checkTargets = previous.checkTargets;
                next.songSets = previous.songSets; next.checkSetRanks = previous.checkSetRanks;
                next.checkViewBindings = previous.checkViewBindings; next.listeningChecks = previous.listeningChecks;
                next.presetId = previous.presetId; next.checkId = previous.checkId;
                next.candidateId = previous.candidateId; next.cueId = previous.cueId;
                next.presetName = previous.presetName; next.checkLabel = previous.checkLabel;
                next.candidateName = previous.candidateName; next.cueLabel = previous.cueLabel;
                next.selectedVersionId = previous.selectedVersionId;
                next.selectedSongSetId = previous.selectedSongSetId; next.selectedSongId = previous.selectedSongId;
                next.librarySkipped = previous.librarySkipped; next.songSetsIssue = previous.songSetsIssue;
            }
            next.state = loaded.state == RuntimeWorkspaceLoadState::missing
                ? RuntimeState::waiting : RuntimeState::rejected;
            next.rejectionCode = loaded.rejectionCode;
            publish (std::move (next));
            return;
        }
        {
            // 新しい公開を断って前の公開のまま使っている（ファイルが一時的に無いだけのときは言わない）。B の画面が言う。
            const juce::ScopedLock lock (stateLock);
            retainedPublicationIssue = loaded.state == RuntimeWorkspaceLoadState::retainedPrevious
                && loaded.rejectionCode != "reference_library_missing" && loaded.rejectionCode != "reference_manifest_missing"
                ? loaded.rejectionCode : juce::String {};
        }
        const bool publicationChanged = workspace && workspace->publicationHash != loaded.workspace->publicationHash;
        if (prepareBeforeReturn.load (std::memory_order_acquire) && publicationChanged
            && bSelected.load (std::memory_order_acquire))
        {
            Snapshot audible; std::uint64_t gate;
            { const juce::ScopedLock lock (stateLock); audible = currentSnapshot; gate = activeOutputGateToken.load(); }
            if (const auto change = audibleSelectionChange (*loaded.workspace, audible, sourceRepository,
                                                            configuration.channels, versionComparison); change != 0)
            {
                const juce::ScopedLock lock (stateLock);
                if (requestedConfiguration.generation == configuration.generation && gate != 0 && gate == activeOutputGateToken.load()
                    && currentSnapshot.playbackIdentity == audible.playbackIdentity && bSelected.load())
                {
                    publicationReturn.store (change, std::memory_order_release);  // 画面が A へ戻した理由を言う
                    failClosedToA();
                }
            }
        }
        // visualBinding の読む workspace は現行構成からだけ。
        { const juce::ScopedLock lock (stateLock);
          if (requestedConfiguration.generation != configuration.generation) return;
          workspace = loaded.workspace; }
        if (versionComparison && workspace->independentVersions)
        {
            const ReferenceChoice original { selection.presetId, selection.checkId, selection.candidateId, selection.cueId };
            const auto key = workspace->publicationHash + ":" + original.target() + ":" + juce::String (selection.generation);
            if (legacyVersionLookupKey != key)
            {
                legacyVersionLookupKey = key;
                const auto id = migrateLegacyVersionChoice (root, *workspace, original);
                if (id.isNotEmpty())
                {
                    const juce::ScopedLock lock (stateLock);
                    if (requestedSelection.generation == selection.generation && requestedConfiguration.generation == configuration.generation)
                    {
                        legacyVersionChoice = original.target();
                        selection.presetId = id; selection.checkId = id; selection.candidateId = id; selection.cueId = id;
                        requestedSelection = selection;
                    }
                }
            }
        }
        libraryReceived.store (workspace->library, std::memory_order_release);
        if (reportsLibraryReceived.load (std::memory_order_acquire))
            libraryReceivedWriter.observe (configuration.identity, *workspace, nowMs);
        appliedSelectionGeneration.store (selection.generation, std::memory_order_release);
        const auto missingSelection = [&] (bool libraryVersionOmitted = false) {
            const juce::ScopedLock lock (stateLock);
            if (requestedConfiguration.generation != configuration.generation
                || requestedSelection.generation != selection.generation) return;
            failClosedToA (libraryVersionOmitted);
            Snapshot next;
            next.state = RuntimeState::waiting;
            next.rejectionCode = "reference_selection_unavailable";
            next.presetId = selection.presetId; next.checkId = selection.checkId;
            next.candidateId = selection.candidateId; next.cueId = selection.cueId;
            next.manifestRevision = workspace->manifest.revision;
            appendPresetOptions (next, *workspace, configuration.channels);
            publish (std::move (next));
        };
        const auto publishUnavailable = [&] (Snapshot next) {
            const juce::ScopedLock lock (stateLock);
            if (requestedConfiguration.generation != configuration.generation
                || requestedSelection.generation != selection.generation) return;
            failClosedToA();
            publish (std::move (next));
        };
        const RuntimePreset* preset = findPreset (*workspace, selection.presetId);
        if (workspace->library && selection.presetId.isNotEmpty() && preset == nullptr)
        { missingSelection (workspace->independentVersions && workspace->versionListingUnambiguous
            && workspace->listedVersionEntries.count (selection.presetId) == 0); return; }
        if (songsOnly.load (std::memory_order_acquire) && (preset == nullptr || ! preset->songEntry))
        { missingSelection(); return; }  // B は曲を選ぶまで何も準備しない
        if (preset == nullptr)
            preset = findPreset (*workspace, workspace->manifest.activePresetId);
        if (preset == nullptr && ! workspace->presets.empty())
            preset = &workspace->presets.front();
        if (preset == nullptr || preset->checks.empty())
        {
            Snapshot next;
            next.state = RuntimeState::waiting;
            next.rejectionCode = "reference_checks_empty";
            if (preset != nullptr) { next.presetId = preset->sourcePresetArtifact.presetId; next.presetName = preset->name; }
            next.manifestRevision = workspace->manifest.revision;
            appendPresetOptions (next, *workspace, configuration.channels);
            publishUnavailable (std::move (next));
            return;
        }
        const RuntimeCheck* check = findCheck (*preset, selection.checkId);
        if (workspace->library && selection.checkId.isNotEmpty() && check == nullptr)
        { missingSelection(); return; }
        if (check == nullptr) check = &preset->checks.front();
        if (check->candidates.empty())
        {
            Snapshot next;
            next.state = RuntimeState::waiting;
            next.rejectionCode = "reference_candidates_empty";
            next.presetId = preset->sourcePresetArtifact.presetId;
            next.presetName = preset->name;
            next.checkId = check->checkId;
            next.checkLabel = check->label;
            next.manifestRevision = workspace->manifest.revision;
            next.hostSampleRateHz = static_cast<std::int64_t> (
                std::llround (configuration.sampleRate));
            appendPresetOptions (next, *workspace, configuration.channels);
            for (const auto& item : preset->checks)
                next.checks.push_back ({ item.checkId, item.label, {}, false });
            publishUnavailable (std::move (next));
            return;
        }
        const RuntimeCandidate* candidate = findCandidate (*check, selection.candidateId);
        if (candidate == nullptr) candidate = findCandidate (*check, {});
        if (workspace->library)
        {
            candidate = &check->candidates.front();
            for (const auto& item : check->candidates)
                if (item.candidateId == selection.candidateId) candidate = &item;
            if (selection.candidateId.isNotEmpty() && candidate->candidateId != selection.candidateId)
            { missingSelection(); return; }
        }
        if (candidate == nullptr || ! candidate->prepared || candidate->cues.empty())
        {
            Snapshot next;
            next.state = RuntimeState::waiting;
            next.rejectionCode = candidate != nullptr && ! candidate->prepared
                ? "reference_source_unavailable" : "reference_cues_empty";
            next.presetId = preset->sourcePresetArtifact.presetId;
            next.presetName = preset->name;
            next.checkId = check->checkId;
            next.checkLabel = check->label;
            // 準備中・見つからない曲も、見出しは選んだ曲の名前（役の名前「REF」にしない）。
            if (candidate != nullptr) { next.candidateId = candidate->candidateId; next.candidateName = next.title = candidate->displayName; }
            next.manifestRevision = workspace->manifest.revision;
            next.hostSampleRateHz = static_cast<std::int64_t> (
                std::llround (configuration.sampleRate));
            appendPresetOptions (next, *workspace, configuration.channels);
            for (const auto& item : preset->checks)
                next.checks.push_back ({ item.checkId, item.label, {}, false });
            for (const auto& item : check->candidates)
                next.candidates.push_back ({ item.candidateId, item.displayName,
                    preset->sourcePresetArtifact.revisionId, ! item.prepared });
            publishUnavailable (std::move (next));
            return;
        }
        // B の曲（songEntry）は Kirin OS が決めた既定の Cue だけで鳴らす（B に Cue を選ぶ画面は無い）。
        // 既定の Cue が Kirin OS で変わっても、前の Cue に縛られない（保存もしない）。
        const RuntimeCue* cue = preset->songEntry ? nullptr : findCue (*candidate, selection.cueId);
        if (workspace->library && ! preset->songEntry && selection.cueId.isNotEmpty() && cue == nullptr)
        { missingSelection(); return; }
        if (cue == nullptr) cue = findCue (*candidate, candidate->defaultCueId);
        if (cue == nullptr) cue = &candidate->cues.front();
        Snapshot next;
        if (versionComparison && preset->versionEntry && preset->changeNotesReceipt)
        {
            const auto& receipt = *preset->changeNotesReceipt;
            const auto key = juce::String(configuration.generation) + ":" + preset->sourcePresetArtifact.sha256
                + ":" + receipt.sha256 + ":" + candidate->sourceIdentityKey;
            if (key != changeNotesCacheKey || !changeNotesCache.notes)
            { changeNotesCache = readChangeNotes(root, receipt, *candidate); changeNotesCacheKey = key; }
            next.changeNotes = changeNotesCache.notes;
            next.changeNotesConfigurationGeneration = configuration.generation;
            next.changeNotesSelectionGeneration = selection.generation;
            next.changeNotesIssue = changeNotesCache.issue;
           #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
            observeReferenceTestNotesAcceptedBoundary(this, receipt.sha256.toRawUTF8(), selection.generation);
           #endif
        }
        else
        {
            changeNotesCacheKey.clear(); changeNotesCache = {};
            if (versionComparison && preset->versionEntry) next.changeNotesIssue = preset->changeNotesIssue;
        }
        { // File IO above never holds the control lock or publishes into a newer selection.
            const juce::ScopedLock lock(stateLock);
            if (requestedConfiguration.generation != configuration.generation
                || requestedSelection.generation != selection.generation) return;
        }
        next.state = RuntimeState::verifying;
        next.presetId = preset->sourcePresetArtifact.presetId;
        next.checkId = check->checkId;
        next.candidateId = candidate->candidateId;
        next.cueId = cue->cueId;
        next.presetName = preset->name;
        next.checkLabel = check->label;
        next.candidateName = candidate->displayName;
        next.cueLabel = cue->label;
        next.title = candidate->displayName;
        next.sourceKind = candidate->sourceKind;
        next.comparisonMode = check->comparisonMode;
        next.presentationLayout = RuntimeV2PresentationRepository::text (
            presentationRepository.load (configuration.identity.workId));
        next.viewBindings = check->viewBindings;
        next.hostSampleRateHz = static_cast<std::int64_t> (std::llround (configuration.sampleRate));
        next.aBindingAvailable = activeABinding.has_value();
        next.aRecordingId = activeABinding ? activeABinding->recordingId : juce::String {};
        next.aCaptureAvailable = aCapture.currentReceipt().has_value();
        next.manifestRevision = workspace->manifest.revision;
        appendPresetOptions (next, *workspace, configuration.channels);
        for (const auto& item : preset->checks)
            next.checks.push_back ({ item.checkId, item.label, {}, false });
        for (const auto& item : check->candidates)
            next.candidates.push_back ({ item.candidateId, item.displayName,
                preset->sourcePresetArtifact.revisionId, ! item.prepared });
        for (const auto& item : candidate->cues)
            next.cues.push_back ({ item.cueId, item.label, {}, false });
        const auto selectedSource = loadVerifiedSelectionSource (*candidate, selection, configuration.generation, next, nowMs);
        if (! selectedSource) return;
        if (versionComparison && preset->versionEntry)
            observeVersionRemount (configuration, selection, loaded, *candidate, *selectedSource);
        const auto selectedCueLabel = cue->label;
        RuntimeCue wholeCue;
        if (versionComparison && candidate->sourceKind == "work_version")
        {
            wholeCue = wholeVersionCue (*cue, *selectedSource);
            cue = &wholeCue;
            next.cueLabel = wholeCue.label;
            next.comparisonMode = "loudness_match";
        }
        const auto mediaKey = workspace->library ? runtimeSourceAudioIdentity (*selectedSource)
            : candidate->sourceArtifact.sha256;
        auto publicationKey = runtimeSelectionPlaybackIdentity (
            *preset, *check, *candidate, *cue, workspace->library ? mediaKey : juce::String {});
        appendPlaybackIdentity (publicationKey, juce::String (next.hostSampleRateHz));
        appendPlaybackIdentity (publicationKey, juce::String (configuration.channels));
        next.playbackIdentity = publicationKey;
        // C は新しい選択をいつも裏で準備する。V は鳴っているあいだだけ（鳴っていなければ保つ音が無い）。
        const bool keepsAudible = prepareBeforeReturn.load (std::memory_order_acquire)
            && (!versionComparison || bSelected.load (std::memory_order_acquire));
        if (!keepsAudible && publicationKey != activePublishedSelectionKey)
        {
            revokeAuditionPublication();
            if (blind.ongoing())
            {
                if (!versionBlindWaiting.load (std::memory_order_acquire)) invalidateBlind();
            }
            else selectA();
        }
        next.sourceSampleRateHz = selectedSource->audio.sampleRateHz;
        // OS-prepared display evidence is independent of permission to resample audition audio.
        // Read the existing bounded projections, without adding a decoder, analysis or RT work.
        const auto measurement = measurementRepository.load (*selectedSource);
        if (measurement.accepted())
        {
            next.detailedMeasurement = measurement.measurement;
            next.measurementAvailable = true;
        }
        // Cue の Kirin OS の値（ranges）。C の Match と B の追従に使う。V は曲全体の位置合わせで合わせる。
        // 曲全体の範囲（SONG の比べる値）も同じ ranges から読む。
        if (! versionComparison)
        {
            const auto levels = readRangeLevels (root, *workspace, *candidate, *cue, *selectedSource);
            if (const auto& level = levels.cue)
            {
                next.cueLevelAvailable = true;
                next.cueIntegratedLoudness = level->integratedLoudness;
                next.cueMaximumTruePeakDbtp = level->maximumTruePeakDbtp;
                next.cueSpectrum = level->spectrum;
                next.cuePart = level->part;
            }
            if (levels.song) { next.songSpectrum = levels.song->spectrum; next.songIntegratedLoudness = levels.song->integratedLoudness; }
        }
        next.cueWindowBlocks = cueWindowBlocks (cue->startSample, cue->endSample, cue->sampleRateHz);
        next.cueLengthBlocks = cueLengthBlocks (cue->startSample, cue->endSample, cue->sampleRateHz);
        if (selectedSource->audio.sampleRateHz > 0)
            next.sourceDurationSeconds = static_cast<double> (selectedSource->audio.totalSampleFrames) / static_cast<double> (selectedSource->audio.sampleRateHz);
        if (cue->sampleRateHz > 0)  // C の画面の Cue の時間軸
        {
            next.cueStartSeconds = static_cast<double> (cue->startSample) / static_cast<double> (cue->sampleRateHz);
            next.cueEndSeconds = static_cast<double> (cue->endSample) / static_cast<double> (cue->sampleRateHz);
            next.cueLoops = cue->loopEnabled;
        }
        for (const auto& binding : check->profileBindings)
        {
            const auto profile = profileRepository.load (binding.profileArtifact);
            if (profile.accepted()) next.profiles.push_back (profile.profile);
        }
        next.alignmentPrepared = alignmentRepository.load (*selectedSource).accepted();
        // サンプルレートの変換は自動（試聴コピーだけを変換し、元のファイルは変えない）。承認を待たない。
        const bool rateDiffers = selectedSource->audio.sampleRateHz != next.hostSampleRateHz;
        const auto mappedCueStart = outputSample (cue->startSample, cue->sampleRateHz, next.hostSampleRateHz);
        const auto mappedCueEnd = outputSample (cue->endSample, cue->sampleRateHz, next.hostSampleRateHz);
        WorkspaceSelection prepared;
        prepared.configuration = configuration; prepared.selection = selection;
        prepared.next = std::move (next); prepared.candidate = *candidate;
        prepared.cue = *cue; prepared.source = selectedSource;
        prepared.songEntry = preset->songEntry;
        prepared.sourceTemplateArtifact = preset->sourceTemplateArtifact;
        prepared.preparedAtMs = nowMs;
        prepared.sourceKey = mediaKey + ":" + juce::String (prepared.next.hostSampleRateHz)
            + ":" + (rateDiffers ? "converted" : "native");
        prepared.event = { configuration.identity, workspace->manifest.revision,
            preset->sourcePresetArtifact, prepared.next.presetName, prepared.next.checkId,
            prepared.next.checkLabel, prepared.next.candidateId, prepared.next.candidateName,
            prepared.next.cueId, selectedCueLabel, prepared.next.comparisonMode, preset->versionEntry };
        prepared.adoptionKey = configuration.identity.runtimeInstanceId + ":"
            + juce::String (configuration.identity.hostProcessId) + ":" + configuration.identity.workId + ":"
            + juce::String (workspace->manifest.revision) + ":" + preset->sourceTemplateArtifact.sha256
            + ":" + preset->sourcePresetArtifact.sha256;
        // B の同じ音源が公開し直されただけなら、開いている面をそのまま使う（読み終えたページを捨てない）。
        const bool openAlready = songsOnly.load (std::memory_order_acquire)
            && prepared.sourceKey == activeSourceKey && currentPages().sourceOpen();
        if (keepsAudible && (publicationKey != activePublishedSelectionKey
                             || (!ready.load (std::memory_order_acquire) && !openAlready)))
        {
            prepared.staged = true;
            if (vSwap)
            {
                { const juce::ScopedLock lock (stateLock); cancelVReaderSwapLocked(); }
                if (retireVReaderSwap (vSwap->serial) != AudioPages::Retirement::released) return;
            }
            if (!releaseDiscardedBank()) return;
            auto& staging = nextPages();
            const auto pinned = std::make_shared<revision_detail::PinnedSource> (selectedSource);
           #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
            observeReferenceSwitchPages (this, selection.generation, *selectedSource, true);
           #endif
            const auto failure = staging.openPinned (pinned, sourceRepository, configuration.sampleRate, configuration.channels, true,
                songsOnly.load (std::memory_order_acquire) ? mappedCueStart : std::int64_t { -1 });
           #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
            observeReferenceSwitchPages (this, selection.generation, *selectedSource, false);
           #endif
            if (failure.isNotEmpty())
            {
                if (holdSelectionForSourceRetry (failure, failure != "reference_source_revalidating")) return;
                failClosedToA(); prepared.next.state = failure == "reference_source_revalidating" ? RuntimeState::waiting : RuntimeState::rejected;
                prepared.next.rejectionCode = failure; publish (std::move (prepared.next)); return;
            }
            if (versionComparison)
            {
                prepared.stagedBank = &staging;
                prepared.stagedOpen = staging.openGeneration();
            }
            staging.setPinnedCue (mappedCueStart, mappedCueEnd, true);
            staging.request (mappedCueStart); staging.service();
            {
                const juce::ScopedLock lock (stateLock);
                // V の gain は位置合わせの観測差から決まるので、A の音量を待たない。
                preparedReturn = {selection.generation, prepared.next.cueWindowBlocks,
                    versionComparison ? PreparedLevel::none
                        : prepared.next.comparisonMode == "loudness_match" ? PreparedLevel::loudness
                        : prepared.next.comparisonMode == "peak_match" ? PreparedLevel::peak : PreparedLevel::none,
                    true, false};
            }
            preparedWorkspace = std::move (prepared);
            KIRIN_REFERENCE_COMMIT_FOR_TEST();
            servicePreparedWorkspace (configuration);
            return;
        }
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "finish_selection"); finishWorkspaceSelection (std::move (prepared));
    }
}
