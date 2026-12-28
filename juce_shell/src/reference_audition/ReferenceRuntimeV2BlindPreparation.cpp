#include "../HyphaHighQualitySrcKernel.h"
#include "ReferenceRuntimeV2Controller.h"
#include "ReferenceRuntimeV2PlaybackIdentity.h"
#include "ReferenceContentAlignment.h"
#include "ReferencePendingAudition.h"
#include "ReferenceCopyCorrespondence.h"
#include <chrono>
#include <cmath>
#include <limits>
namespace hypha::reference_audition
{
    namespace {
        std::int64_t outputSample (std::int64_t sample, std::int64_t from, std::int64_t to)
        { return high_quality_src::outputSample(sample,from,to); }

        std::optional<std::int64_t> predictSourceStart (std::int64_t hostPosition,
                                                        std::int64_t aStart, std::int64_t bStart,
                                                        std::int64_t hostRate, std::int64_t sourceRate,
                                                        std::int64_t sourceFrames) noexcept
        {
            if (hostRate <= 0 || sourceRate <= 0 || sourceFrames <= 0
                || bStart < 0 || bStart >= sourceFrames
                || (aStart > 0 && hostPosition < std::numeric_limits<std::int64_t>::min() + aStart)
                || (aStart < 0 && hostPosition > std::numeric_limits<std::int64_t>::max() + aStart))
                return {};
            const auto delta = hostPosition - aStart;
            const auto sourceDelta = std::round (static_cast<long double> (delta) * sourceRate / hostRate);
            const auto begin = static_cast<long double> (-bStart);
            const auto end = static_cast<long double> (sourceFrames - bStart);
            if (sourceDelta < begin || sourceDelta >= end) return {};
            return bStart + static_cast<std::int64_t> (sourceDelta);
        }
    }
    void RuntimeV2Controller::retirePositionSearch()
    {
        retireVersionSearch (positionSearch.search);
        positionSearch = {};
    }

    // 探し終えたら true。作業スレッドで待つと A の窓を受け取れず、窓が消えて探し直しになる。
    bool RuntimeV2Controller::finishPositionSearch (
        const std::shared_ptr<const RuntimeACaptureAudio>& capture, const std::shared_ptr<const RuntimeSource>& source,
        const std::shared_ptr<const RuntimeDetailedMeasurement>& measurement, std::optional<std::int64_t> expected,
        RuntimeContentAlignment& found)
    {
        auto& running = positionSearch;
        if (running.search.valid() && running.expected != expected) retirePositionSearch();  // 探している間に写像が替わった
        if (!running.search.valid())
        {
            running.search = searchAlignment (capture, source, measurement, expected, chain_trace::VersionSearch::first);
            if (!running.search.valid()) return false;  // thread を作れない。次の周期にやり直す
            running.capture = capture; running.expected = expected; running.announced = false;
        }
        if (running.search.wait_for (std::chrono::seconds (0)) == std::future_status::timeout) return false;
        try { found = running.search.get(); } catch (...) { found.reason = "reference_alignment_waiting_for_content"; }
        running.capture.reset();
        return true;
    }

    bool RuntimeV2Controller::positionSearchJustFinished()
    {
        auto& running = positionSearch;
        if (!running.search.valid() || running.announced
            || running.search.wait_for (std::chrono::seconds (0)) == std::future_status::timeout) return false;
        return running.announced = true;
    }

    void RuntimeV2Controller::serviceBlindPreparation (const Configuration& configuration,
        const RuntimeCandidate& candidate, const RuntimeCue& cue,
        const std::shared_ptr<const RuntimeSource>& selectedSource, Snapshot& next,
        const StagedVersionPosition* staged)
    {
        const auto hostRate = next.hostSampleRateHz;
        const auto mappedCueStart = outputSample (cue.startSample, cue.sampleRateHz, hostRate);
        const auto mappedCueEnd = outputSample (selectedSource->effectiveCueEnd(cue.endSample, cue.sampleRateHz), cue.sampleRateHz, hostRate);
        const auto cueKey = runtimeCuePlaybackIdentity (cue);
        // V を鳴らしたまま確かめた位置は、その窓のまま使う。同じ窓で校正すれば探し直さず、音が A に戻る時間が延びない。
        const bool stagedPosition = staged != nullptr && staged->match != nullptr
            && staged->capture->continuity == aCapture.continuity();
        auto capturedA = stagedPosition ? staged->capture : aCapture.currentAudio();
        std::optional<std::uint64_t> confirmedContinuity;
        bool confirmedCopy = false;
        const bool libraryVersion = versionComparison && configuration.identity.library
            && candidate.sourceKind == "work_version" && candidate.sourceWorkId.isNotEmpty()
            && candidate.sourceRecordingId.isNotEmpty() && candidate.sourceVersionId.isNotEmpty();
        // For a copy profile, retain calibration as a candidate after a seek.
        // Normal V verifies current PCM before every output block, so a short
        // loop need not supply another full capture. Blind keeps its full proof.
        if (libraryVersion && capturedA && capturedA->continuity != aCapture.continuity())
            capturedA.reset();
        const bool blindIdentityMatches = libraryVersion || (activeABinding
            && activeABinding->workId == configuration.identity.workId
            && activeABinding->recordingId == candidate.sourceRecordingId
            && candidate.sourceKind == "work_version"
            && candidate.sourceWorkId == configuration.identity.workId
            && candidate.sourceVersionId.isNotEmpty());
        const auto nextBlindContextKey = blindIdentityMatches
            ? (libraryVersion ? configuration.identity.runtimeInstanceId : activeABinding->bindingId)
                + ":" + runtimeSourceAudioIdentity (*selectedSource) + ":"
                + cueKey + ":" + juce::String (next.hostSampleRateHz)
            : juce::String {};
        if (nextBlindContextKey != blindContextKey)
        {
            retirePositionSearch();
            const bool reattaching = verifiedBlindReattach (candidate, *selectedSource, next.manifestRevision);
            if (!reattaching)
            {
                if (blind.ongoing()) invalidateBlind();
                blind.clear();
                calibrationObservation.clear();
            }
            blindPreparationKey.clear();
            blindContextKey = nextBlindContextKey;
        }
        // 探している途中の窓は結果が出るまで見続ける。シークの前の窓の結果は使わない。
        if (stagedPosition || (positionSearch.capture != nullptr && positionSearch.capture->continuity != aCapture.continuity()))
            retirePositionSearch();
        if (positionSearch.capture != nullptr) capturedA = positionSearch.capture;
        const auto nextBlindKey = blindIdentityMatches && capturedA != nullptr
            ? referenceObservationIdentity (*capturedA) + ":" + juce::String (capturedA->continuity)
                + ":" + candidate.sourceArtifact.sha256 + ":"
                + cueKey + ":" + juce::String (next.hostSampleRateHz)
            : juce::String {};
        if (!libraryVersion && nextBlindKey.isEmpty() && blindPreparationKey.isNotEmpty()
            && ! blind.ongoing())
        {
            blind.clear();
            blindPreparationKey.clear();
        }
        // A verified source revision without full-source True Peak cannot be
        // calibrated by waiting for another position-search window.
        const bool missingVersionLevel = libraryVersion && (!selectedSource->measurementSummary
            || !selectedSource->measurementSummary->maximumTruePeakDbtp
            || !std::isfinite (*selectedSource->measurementSummary->maximumTruePeakDbtp));
        if (!missingVersionLevel && blindIdentityMatches && capturedA != nullptr
            && nextBlindKey != blindPreparationKey)
        {
            bool searchWholeSong = false;
            do
            {
                searchWholeSong = false;
                if (libraryVersion && next.detailedMeasurement)
                {
                    const auto previous = blind.snapshot();
                    const auto predicted = previous.eligible
                        ? predictSourceStart (capturedA->startSample, previous.aStartSample, previous.bStartSample,
                                              hostRate, previous.bSampleRateHz, selectedSource->effectiveSampleFrames())
                        : std::nullopt;
                    // Seeking outside the known B mapping cannot reuse it for
                    // a following block. Withdraw it before a fresh whole-song search.
                    if (previous.eligible && !predicted)
                    {
                        retirePositionSearch();
                        if (blind.ongoing()) { invalidateBlind(); break; }
                        failClosedToAFromAudioThread(); blind.clear(); calibrationObservation.clear();
                        searchWholeSong = true; continue;
                    }
                    RuntimeContentAlignment matched;
                    if (stagedPosition && !previous.eligible) matched = *staged->match;
                    else if (!finishPositionSearch (capturedA, selectedSource, next.detailedMeasurement,
                                                    predicted, matched))
                    {
                        if (!previous.eligible) next.rejectionCode = positionSearch.reason;
                        break;
                    }
                    const auto revisionFailure = sourceRepository.verifySourceRevision (*selectedSource);
                    if (revisionFailure.isNotEmpty())
                    {
                        next.rejectionCode = revisionFailure;
                        break;
                    }
                    const bool mappingChanged = previous.eligible
                        && ((capturedA->cuePcmSha256 == previous.aCuePcmSha256 && capturedA->startSample != previous.aStartSample)
                            || (matched.established && predicted && referenceAlignmentMoved (matched.sourceStartSample, *predicted, previous.bSampleRateHz, hostRate))
                            || matched.reason == "reference_alignment_content_changed"
                            || matched.reason == "reference_alignment_timing_changed");
                    const bool calibrationChanged = previous.eligible && matched.established
                        && calibrationObservation.changed (*capturedA, matched.sourceStartSample, selectedSource->audio.sampleRateHz);
                    bool prepared = false;
                    bool attemptedPreparation = false;
                    const auto prepare = [&] {
                        attemptedPreparation = true;
                        return blind.prepareWholeSong (*capturedA, *selectedSource, matched);
                    };
                    if (mappingChanged || calibrationChanged)
                    {
                        if (blind.ongoing()) invalidateBlind();
                        else
                        {
                            failClosedToAFromAudioThread(); blind.clear(); calibrationObservation.clear();
                            // 違うと分かった写像では鳴らさない。曲の全体はすぐ裏で探す
                            if (mappingChanged) { searchWholeSong = true; continue; }
                            if (matched.established) prepared = prepare();
                        }
                    }
                    else if (matched.established && !previous.eligible && !blind.ongoing())
                        prepared = prepare();
                    if (prepared || (matched.established && previous.eligible && !mappingChanged && !calibrationChanged))
                    {
                        calibrationObservation.remember (capturedA, matched.sourceStartSample, selectedSource->audio.sampleRateHz);
                        confirmedCopy = referenceCopyCorresponds (capturedA->interleaved.size(),
                            [&] (size_t i) { return capturedA->interleaved[i]; },
                            [&] (size_t i) { return matched.alignedProbe[i]; });
                        confirmedContinuity = capturedA->continuity;
                    }
                    // Silence or an ambiguous passage cannot replace a proven map.
                    // A positively detected timing change returns to A before rematching.
                    if (matched.reason != "reference_alignment_busy"
                        && (!blind.ongoing() || (previous.eligible && !mappingChanged && !calibrationChanged)))
                        blindPreparationKey = nextBlindKey;
                    positionSearch.reason = !previous.eligible && !matched.established ? matched.reason : juce::String {};
                    if (positionSearch.reason.isNotEmpty()) next.rejectionCode = positionSearch.reason;
                    if (attemptedPreparation && !prepared)
                    {
                        next.rejectionCode = blind.snapshot().rejectionCode;
                        if (next.rejectionCode.isEmpty())
                            next.rejectionCode = "reference_version_preparing";
                    }
                }
                else if (!libraryVersion)
                {
                    if (blind.ongoing()) invalidateBlind();
                    if (blind.prepare (capturedA, candidate, cue, selectedSource, true)) blindPreparationKey = nextBlindKey;
                }
            } while (searchWholeSong);
        }
        const auto blindState = blind.snapshot();
        const auto nextContentMappingKey = blindState.eligible
            ? blindContextKey + ":" + juce::String (blindState.aStartSample) + ":"
                + juce::String (blindState.bStartSample)
            : juce::String {};
        if (nextContentMappingKey.isNotEmpty()
            && nextContentMappingKey != activeContentMappingKey)
        {
            const juce::ScopedLock mappingLock (mappingWriteLock);
            mappingGeneration.fetch_add (1, std::memory_order_acq_rel);
            cueStart.store (mappedCueStart, std::memory_order_relaxed);
            cueEnd.store (mappedCueEnd, std::memory_order_relaxed);
            cueLoops.store (cue.loopEnabled, std::memory_order_relaxed);
            bHostAnchor.store (high_quality_src::nearestOutputSample (
                blindState.aStartSample, blindState.aSampleRateHz, hostRate),
                std::memory_order_relaxed);
            bSourceAnchor.store (high_quality_src::nearestOutputSample (
                blindState.bStartSample, blindState.bSampleRateHz, hostRate),
                std::memory_order_relaxed);
            sampleLocked.store (false, std::memory_order_relaxed);
            mappingGeneration.fetch_add (1, std::memory_order_release);
            activeContentMappingKey = nextContentMappingKey;
        }
        else if (nextContentMappingKey.isEmpty() && activeContentMappingKey.isNotEmpty())
        {
            const juce::ScopedLock mappingLock (mappingWriteLock);
            mappingGeneration.fetch_add (1, std::memory_order_acq_rel);
            cueStart.store (mappedCueStart, std::memory_order_relaxed);
            cueEnd.store (mappedCueEnd, std::memory_order_relaxed);
            cueLoops.store (cue.loopEnabled, std::memory_order_relaxed);
            sampleLocked.store (candidate.sourceKind == "work_version"
                                && candidate.sourceWorkId == configuration.identity.workId,
                                std::memory_order_relaxed);
            bHostAnchor.store (latestHostPosition.load (std::memory_order_acquire),
                               std::memory_order_relaxed);
            bSourceAnchor.store (mappedCueStart, std::memory_order_relaxed);
            mappingGeneration.fetch_add (1, std::memory_order_release);
            activeContentMappingKey.clear();
        }
        if (confirmedContinuity)
        {
            if (verifiedBlindReattach (candidate, *selectedSource, next.manifestRevision))
                blindReattachAlignment = *confirmedContinuity;
            const juce::ScopedLock mappingLock (mappingWriteLock);
            // These stamps confirm the existing anchors; they do not replace the
            // map or discard its plotted history. Anchor changes above own the seqlock.
            contentMappingContinuity.store (*confirmedContinuity, std::memory_order_release);
            copyCorrespondence.store (confirmedCopy, std::memory_order_release);
        }
        currentPages().request (mappedSourcePosition (latestHostPosition.load()));
        currentPages().service();
        const bool currentMap = !copyCorrespondence.load (std::memory_order_acquire)
            || contentMappingContinuity.load (std::memory_order_acquire) == aCapture.continuity();
        next.state = libraryVersion && !blindState.eligible && !blind.ongoing() ? RuntimeState::waiting : RuntimeState::ready;
        if (next.state == RuntimeState::waiting && missingVersionLevel)
            next.rejectionCode = versionLevelUnavailable;
        else if (next.state == RuntimeState::waiting && next.rejectionCode.isEmpty())
        {
            const auto& lastReason = blindState.rejectionCode;
            next.rejectionCode = lastReason == "reference_blind_gain_unavailable"
                || lastReason == "reference_blind_calibration_unavailable"
                ? lastReason : juce::String ("reference_alignment_waiting_for_content");
        }
        next.blindEligible = blindState.eligible && (blind.ongoing() || currentMap);
        next.blindLowerAApprovalRequired = blindState.lowerAApprovalRequired;
        next.blindRequiredAAttenuationDb = blindState.requiredAAttenuationDb;
    }
}
