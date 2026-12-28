#include "ReferenceRuntimeV2Controller.h"
#include "ReferenceObservationTestHook.h"
#include "ReferenceTrackingGain.h"
#include "ReferencePeakCeiling.h"
#include "ReferenceCopyCorrespondence.h"

#include <cmath>
#include <limits>

namespace hypha::reference_audition
{
    namespace
    {
        float gainFromDecibels (double gainDb)
        {
            return static_cast<float> (std::pow (10.0, gainDb / 20.0));
        }

        double unavailable() noexcept
        {
            return std::numeric_limits<double>::quiet_NaN();
        }
    }

    RuntimeV2Controller::MatchLevels RuntimeV2Controller::matchLevels (
        const RuntimeSource& source, bool cueLevel, double cueLoudness, double cuePeak, double loudnessOffset) const noexcept
    {
        return matchLevelsFor (followA.load (std::memory_order_acquire), source, cueLevel, cueLoudness, cuePeak, loudnessOffset);
    }

    RuntimeV2Controller::MatchLevels RuntimeV2Controller::matchLevelsFor (bool follow,
        const RuntimeSource& source, bool cueLevel, double cueLoudness, double cuePeak, double loudnessOffset) const noexcept
    {
        const auto& summary = source.measurementSummary;
        // FOLLOW A（B・C）は曲全体を鳴らすので、Cue の値ではなく曲全体の値（Kirin OS の LUFS-I・max TP）で合わせる。
        cueLevel = cueLevel && ! follow;
        const juce::ScopedLock lock (stateLock);
        const bool converted=referenceRateConverted(double(source.audio.sampleRateHz),requestedConfiguration.sampleRate);
        return { loudnessOffset + (cueLevel && ! versionComparison ? cueLoudness
                     : summary && summary->loudnessLufsI ? *summary->loudnessLufsI : unavailable()),
                 cueLevel && ! versionComparison && std::isfinite (cuePeak) ? cuePeak
                     : summary && summary->maximumTruePeakDbtp ? *summary->maximumTruePeakDbtp : unavailable(), converted };
    }

    MatchFailure RuntimeV2Controller::requiredMatchGain (const juce::String& mode, const MatchLevels& levels,
        double aIntegratedLoudness, double aMaximumTruePeakDbtp, double& requiredGain) const noexcept
    {
        requiredGain = 0.0;
        if (mode == "loudness_match")
        {
            if (! std::isfinite (aIntegratedLoudness)) return MatchFailure::liveLevelUnavailable;
            if (! std::isfinite (levels.loudness)) return MatchFailure::sourceLevelUnavailable;
            requiredGain = aIntegratedLoudness - levels.loudness;
        }
        else if (mode == "peak_match")
        {
            if (! std::isfinite (aMaximumTruePeakDbtp)) return MatchFailure::liveLevelUnavailable;
            if (! std::isfinite (levels.peak)) return MatchFailure::sourceLevelUnavailable;
            requiredGain = aMaximumTruePeakDbtp - levels.peak;
        }
        return MatchFailure::none;
    }

    // The gain and facts of one MATCH, computed once for a held audition and for a paired song switch.
    bool RuntimeV2Controller::matchedSelection (const juce::String& comparisonMode, double requiredGain, const MatchLevels& levels,
        double aIntegratedLoudness, double aMaximumTruePeakDbtp, PreparedNormalSelection& prepared, MatchFailure& failure) const noexcept
    {
        if (! std::isfinite (requiredGain)
            || requiredGain < -100.0 || requiredGain > 100.0)
            return false;

        double appliedGain = requiredGain, shortfall = 0.0;
        // 上限は、承認して A を下げている量を足した後の音で見る。届かなければ上限まで上げて鳴らし（足りない量を言う）、
        // 0.5 dB を超えるなら、承認すれば合わせられる下げ幅を添える。
        const auto held = heldAttenuationDb.load (std::memory_order_acquire);
        if (requiredGain + held > 0.0)
        {
            if (! std::isfinite (levels.peak))
            {
                failure = MatchFailure::sourceLevelUnavailable;
                return false;
            }
            shortfall = referencePeakShortfallDb (requiredGain, levels.peak, aMaximumTruePeakDbtp, held, levels.converted);
            appliedGain = requiredGain - shortfall;
        }

        prepared.linearGain = gainFromDecibels (appliedGain);
        prepared.appliedGainDb = appliedGain;
        prepared.anchorGainDb = appliedGain;
        prepared.aIntegratedLoudness = aIntegratedLoudness;
        prepared.aMaximumTruePeakDbtp = aMaximumTruePeakDbtp;
        prepared.adjustedBIntegratedLoudness = std::isfinite (levels.loudness)
            ? levels.loudness + appliedGain : unavailable();
        prepared.adjustedBMaximumTruePeakDbtp = std::isfinite (levels.peak)
            ? levels.peak + appliedGain : unavailable();
        prepared.loudnessDeltaBMinusA = std::isfinite (aIntegratedLoudness)
            && std::isfinite (prepared.adjustedBIntegratedLoudness)
            ? prepared.adjustedBIntegratedLoudness - aIntegratedLoudness : unavailable();
        prepared.truePeakDeltaBMinusA = std::isfinite (aMaximumTruePeakDbtp)
            && std::isfinite (prepared.adjustedBMaximumTruePeakDbtp)
            ? prepared.adjustedBMaximumTruePeakDbtp - aMaximumTruePeakDbtp : unavailable();
        // A normal MATCH is exact or stops at the ceiling. Only explicit original mode uses zero gain.
        prepared.gainLimited = false;
        prepared.peakShortfallDb = shortfall;
        prepared.requiredGainDb = requiredGain;
        prepared.comparisonFallbackOriginal = false;
        // V と、追従にした役（B）の知覚音量の MATCH は窓に追従する。Peak の MATCH と C は固定。
        prepared.tracking = trackingFor (comparisonMode, followA.load (std::memory_order_acquire));
        prepared.valid = true;
        return true;
    }

    // FOLLOW A の B・C は押した時の MATCH（曲全体と A の ALL の窓）で固定し、追従しない。
    TrackingState RuntimeV2Controller::trackingFor (const juce::String& comparisonMode, bool follow) const noexcept
    {
        return ! versionComparison && comparisonMode == "original" ? TrackingState::none
            : versionComparison || (trackingEnabled.load (std::memory_order_acquire) && comparisonMode == "loudness_match" && ! follow)
                ? TrackingState::following : TrackingState::fixed;
    }

    // stateLock を持って呼ぶ。掛ける gain と、画面の値・追従の中心・戻す控えを同じ MATCH にそろえる。
    void RuntimeV2Controller::applyPreparedFactsLocked (const PreparedNormalSelection& prepared) noexcept
    {
        currentSnapshot.appliedGainDb = prepared.appliedGainDb;
        noteShortfallLocked (prepared.peakShortfallDb, prepared.requiredGainDb);
        currentSnapshot.aIntegratedLoudness = prepared.aIntegratedLoudness;
        currentSnapshot.aMaximumTruePeakDbtp = prepared.aMaximumTruePeakDbtp;
        currentSnapshot.adjustedBIntegratedLoudness = prepared.adjustedBIntegratedLoudness;
        currentSnapshot.adjustedBMaximumTruePeakDbtp = prepared.adjustedBMaximumTruePeakDbtp;
        currentSnapshot.loudnessDeltaBMinusA = prepared.loudnessDeltaBMinusA;
        currentSnapshot.truePeakDeltaBMinusA = prepared.truePeakDeltaBMinusA;
        currentSnapshot.gainLimited = prepared.gainLimited;
        currentSnapshot.comparisonFallbackOriginal = prepared.comparisonFallbackOriginal;
        currentSnapshot.rangeShortfallDb = prepared.rangeShortfallDb;
        currentSnapshot.tracking = prepared.tracking;
        trackingAnchorDb = prepared.anchorGainDb;
        heldSelection = { currentSnapshot.playbackIdentity, prepared, true };
        preparedNormalSelection.valid = false;
    }

    bool RuntimeV2Controller::prepareReferenceGain (
        double aIntegratedLoudness,
        double aMaximumTruePeakDbtp,
        std::uint64_t selectionGeneration, const juce::String& expectedPlaybackIdentity) noexcept
    {
        if (! ready.load (std::memory_order_acquire)
            || ! latestPositionValid.load (std::memory_order_acquire)
            || normalSelectionGeneration.load (std::memory_order_acquire)
                != selectionGeneration)
            return false;
        juce::String comparisonMode;
        std::shared_ptr<const RuntimeSource> source;
        std::uint64_t epoch = 0;
        bool cueLevel = false;
        double cueLoudness = unavailable(), cuePeak = unavailable(), loudnessOffset = 0.0;
        {
            const juce::ScopedLock lock (stateLock);
            if (! ready.load (std::memory_order_acquire)
                || normalSelectionGeneration.load (std::memory_order_acquire)
                    != selectionGeneration
                || (expectedPlaybackIdentity.isNotEmpty()
                    && currentSnapshot.playbackIdentity != expectedPlaybackIdentity))
                return false;
            epoch = auditionEpoch.load (std::memory_order_acquire);
            comparisonMode = currentSnapshot.comparisonMode;
            source = publishedSource;
            cueLevel = currentSnapshot.cueLevelAvailable;
            cueLoudness = currentSnapshot.cueIntegratedLoudness;
            cuePeak = currentSnapshot.cueMaximumTruePeakDbtp;
            loudnessOffset = currentSnapshot.sourceLoudnessOffsetLu;
        }
        if (source == nullptr)
            return false;
        // B・C で鳴らすのは Cue なので、Kirin OS の Cue の値（ranges）があればそれで合わせる。無ければ
        // 曲全体の値（Kirin OS で測り直すと Cue の値になる）。V は曲全体の位置合わせの観測差で合わせる。
        const auto levels = matchLevels (*source, cueLevel, cueLoudness, cuePeak, loudnessOffset);
        const auto rejectMatch = [&] (MatchFailure reason, double neededAttenuationDb = 0.0)
        {
            const juce::ScopedLock lock (stateLock);
            if (normalSelectionGeneration.load (std::memory_order_acquire) == selectionGeneration
                && auditionEpoch.load (std::memory_order_acquire) == epoch
                && (expectedPlaybackIdentity.isEmpty() || currentSnapshot.playbackIdentity == expectedPlaybackIdentity))
            {
                failMatchLocked (reason, neededAttenuationDb);
                preparedNormalSelection.valid = false;
            }
            return false;
        };
        PreparedNormalSelection prepared;
        double requiredGain = 0.0;
        if (versionComparison)
        {
            const auto calibration = blind.snapshot();
            if (!calibration.wholeSong || !calibration.eligible) return false;
            requiredGain = calibration.pairedLoudnessDeltaDb;
            aMaximumTruePeakDbtp = calibration.aCueTruePeakDbtp;
            // The paired observation determines gain. It does not establish
            // an integrated whole-song LUFS value for the live, editable A.
            aIntegratedLoudness = unavailable();
        }
        else
        {
            const auto failure = requiredMatchGain (comparisonMode, levels, aIntegratedLoudness, aMaximumTruePeakDbtp, requiredGain);
            if (failure != MatchFailure::none) return rejectMatch (failure);
            if (comparisonMode != "loudness_match" && comparisonMode != "peak_match" && comparisonMode != "original") return false;
        }
        MatchFailure failure = MatchFailure::none;
        if (! matchedSelection (comparisonMode, requiredGain, levels, aIntegratedLoudness, aMaximumTruePeakDbtp, prepared, failure))
            return failure == MatchFailure::none ? false : rejectMatch (failure);
        prepared.auditionEpoch = epoch;
        prepared.selectionGeneration = selectionGeneration;

        const juce::ScopedLock lock (stateLock);
        if (! ready.load (std::memory_order_acquire)
            || auditionEpoch.load (std::memory_order_acquire) != epoch
            || normalSelectionGeneration.load (std::memory_order_acquire) != selectionGeneration
            || (expectedPlaybackIdentity.isNotEmpty() && currentSnapshot.playbackIdentity != expectedPlaybackIdentity))
            return false;
        preparedNormalSelection = prepared;
        return true;
    }

    RuntimeV2Controller::StartResult RuntimeV2Controller::activatePreparedB (
        std::uint64_t selectionGeneration, const std::function<void()>& takeOver) noexcept
    {
        if (dataOnlySelection.load (std::memory_order_acquire)) return StartResult::refused;
        std::uint64_t epoch = 0;
        {
            const juce::ScopedLock lock (stateLock);
            if (! preparedNormalSelection.valid
                || preparedNormalSelection.selectionGeneration != selectionGeneration)
                return StartResult::stale;
            epoch = preparedNormalSelection.auditionEpoch;
        }
        if (! ready.load (std::memory_order_acquire)
            || auditionEpoch.load (std::memory_order_acquire) != epoch
            || normalSelectionGeneration.load (std::memory_order_acquire)
                != selectionGeneration)
            return StartResult::stale;
        if (! latestPlaying.load (std::memory_order_acquire)
            || ! latestPositionValid.load (std::memory_order_acquire))
            return StartResult::preparing;
        const auto observation = inputObservationGeneration.load (std::memory_order_acquire);
        const auto hostPosition = latestHostPosition.load (std::memory_order_acquire);
        restartCueAtPlayhead (hostPosition);
        const auto versionBank = readVersionBankBinding();
        if (versionComparison && !versionBank.bank) return StartResult::preparing;
        const auto mapping = versionComparison ? versionBank.mapping : mappingGeneration.load (std::memory_order_acquire);
        if ((mapping & 1u) != 0) return StartResult::preparing;
        const auto sourcePosition = mappedSourcePosition (hostPosition);
        if (mapping != mappingGeneration.load (std::memory_order_acquire)) return StartResult::preparing;
        std::optional<AudioPages::VersionPositionView> versionPosition;
        if (versionComparison)
        {
            if (!versionBankStillCurrent (versionBank)) return StartResult::preparing;
            versionPosition = versionBank.bank->tryRequestVersionPosition (versionBank.open, sourcePosition);
            if (!versionPosition || !versionPosition->sourceOpen || versionPosition->unavailableReason != 0
                || !versionBankStillCurrent (versionBank))
                return StartResult::preparing;
        }
        const auto length = versionComparison ? versionPosition->length : currentPages().lengthInSamples();
        if (sourcePosition < 0 || sourcePosition >= length)
        {
            if (versionComparison && ((observation & 1u) != 0
                || ! referenceCopyProofCurrent (versionComparison, copyCorrespondence.load (std::memory_order_acquire),
                    contentMappingContinuity.load (std::memory_order_acquire), aCapture.continuity())
                || mapping != mappingGeneration.load (std::memory_order_acquire)
                || observation != inputObservationGeneration.load (std::memory_order_acquire)
                || !versionBankStillCurrent (versionBank)))
                return StartResult::preparing;
            return StartResult::refused;
        }
        if (!versionComparison) currentPages().request (sourcePosition);
        if (!(versionComparison ? versionPosition->ready : currentPages().readyAt (sourcePosition, 1)))
            return StartResult::preparing;
        // The last look before anything else is let go. A refusal that comes after it finds this role already begun.
        KIRIN_REFERENCE_TAKE_OVER_FOR_TEST (false);
        if (startMayNotBegin()) return StartResult::refused;
        if (takeOver) takeOver();
        KIRIN_REFERENCE_TAKE_OVER_FOR_TEST (true);
        const auto gateToken = acquireOutputGate();
        if (gateToken == 0)
            return StartResult::refused;

        const juce::ScopedLock adoption (stateLock);
        bool publicationStillValid = false;
        bool awaitingReattachPublication = false;
        bool versionBankChanged = false;
        std::optional<ReferenceVersionReattachIntent::Clock::time_point> reattachDeadline;
        {
            versionBankChanged = versionComparison && !versionBankStillCurrent (versionBank);
            reattachDeadline = preparedNormalSelection.reattachDeadline;
            awaitingReattachPublication = reattachDeadline && (freshVersionPublicationHash.isEmpty()
                || freshVersionPublicationHash != preparedNormalSelection.reattachPublicationHash);
            publicationStillValid = !awaitingReattachPublication && (!reattachDeadline || ReferenceVersionReattachIntent::Clock::now() < *reattachDeadline)
                && !versionBankChanged && ! dataOnlySelection.load (std::memory_order_acquire)
                && !startMayNotBegin()
                && ready.load (std::memory_order_acquire)
                && auditionEpoch.load (std::memory_order_acquire) == epoch
                && normalSelectionGeneration.load (std::memory_order_acquire)
                    == selectionGeneration
                && preparedNormalSelection.valid
                && preparedNormalSelection.auditionEpoch == epoch
                && preparedNormalSelection.selectionGeneration == selectionGeneration;
            if (!publicationStillValid)
            {
                // A delayed start may have yielded the prepared slot to a newer press.
                // It can retire only the facts it originally tried to adopt.
                if (!versionBankChanged && !awaitingReattachPublication
                    && preparedNormalSelection.auditionEpoch == epoch
                    && preparedNormalSelection.selectionGeneration == selectionGeneration)
                    preparedNormalSelection.valid = false;
            }
            else
            {
                bLinearGain.store (preparedNormalSelection.linearGain, std::memory_order_release);
                applyPreparedFactsLocked (PreparedNormalSelection (preparedNormalSelection));
            }
        }
        if (! publicationStillValid)
        {
            releaseOutputGate (gateToken);
            return versionBankChanged || awaitingReattachPublication ? StartResult::preparing : StartResult::stale;
        }
        if (versionComparison && !versionBankStillCurrent (versionBank))
        {
            releaseOutputGate (gateToken);
            return StartResult::preparing;
        }
        if (reattachDeadline && ReferenceVersionReattachIntent::Clock::now() >= *reattachDeadline)
        {
            releaseOutputGate (gateToken);
            return StartResult::stale;
        }
        activeAuditionEpoch.store (epoch, std::memory_order_release);
        normalReturnToken.store (0, std::memory_order_release);
        publicationReturn.store (0, std::memory_order_release);
        if (reattachDeadline)
            heldSelection.facts.reattachAudibleGate = gateToken;
        firstReattachDeadlineNs.store (reattachDeadline ? std::chrono::duration_cast<std::chrono::nanoseconds> (
            reattachDeadline->time_since_epoch()).count() : 0, std::memory_order_relaxed);
        firstReattachBlock.store (reattachDeadline ? gateToken : 0, std::memory_order_release);
        bSelected.store (true, std::memory_order_release);
        if ((versionComparison && !versionBankStillCurrent (versionBank)) || ! ready.load (std::memory_order_acquire)
            || auditionEpoch.load (std::memory_order_acquire) != epoch
            || normalSelectionGeneration.load (std::memory_order_acquire)
                != selectionGeneration)
        {
            bSelected.store (false, std::memory_order_release);
            activeAuditionEpoch.store (0, std::memory_order_release);
            releaseOutputGate (gateToken);
            return StartResult::stale;
        }
        return StartResult::started;
    }

    bool RuntimeV2Controller::selectB (double loudness, double peak, std::uint64_t generation,
                                      const juce::String& identity) noexcept
    {
        return startB (loudness, peak, generation, identity) == StartResult::started;
    }

    RuntimeV2Controller::StartResult RuntimeV2Controller::startB (
        double loudness, double peak, std::uint64_t queuedGeneration,
        const juce::String& expectedPlaybackIdentity, const std::function<void()>& takeOver) noexcept
    {
        startRefused.store (false, std::memory_order_release);
        if (blind.ongoing() || dataOnlySelection.load (std::memory_order_acquire)) return StartResult::refused;
        if (queuedGeneration == 0 && expectedPlaybackIdentity.isEmpty()
            && bSelected.load (std::memory_order_acquire)) return StartResult::started;
        const auto generation = queuedGeneration != 0 ? queuedGeneration
            : normalSelectionGeneration.fetch_add (1, std::memory_order_acq_rel) + 1;
        const auto currentAttempt = [&]
        {
            const juce::ScopedLock lock (stateLock);
            return normalSelectionGeneration.load (std::memory_order_acquire) == generation
                && (expectedPlaybackIdentity.isEmpty() || currentSnapshot.playbackIdentity == expectedPlaybackIdentity);
        };
        if (!currentAttempt()) return StartResult::stale;
        meetRefusal();
        if (startMayNotBegin()) return StartResult::refused;
        if (revokeAfterFade.load (std::memory_order_acquire)) return StartResult::preparing;
        if (bSelected.load (std::memory_order_acquire)) return StartResult::started;
        if (!ready.load (std::memory_order_acquire) || !latestPositionValid.load (std::memory_order_acquire))
            return StartResult::preparing;
        if (versionComparison && !blind.snapshot().eligible) return StartResult::preparing;
        const auto baseline = bAudibleConfirmations.load (std::memory_order_acquire);
        {
            const juce::ScopedLock lock (stateLock);
            if (normalSelectionGeneration.load (std::memory_order_acquire) != generation
                || (expectedPlaybackIdentity.isNotEmpty() && currentSnapshot.playbackIdentity != expectedPlaybackIdentity))
                return StartResult::stale;
            beginMatchLocked();
        }
        if (!prepareReferenceGain (loudness, peak, generation, expectedPlaybackIdentity))
        {
            if (!currentAttempt()) return StartResult::stale;
            return versionComparison && !blind.snapshot().eligible ? StartResult::preparing : StartResult::refused;
        }
        const auto result = activatePreparedB (generation, takeOver);
        if (result == StartResult::started)
        {
            const juce::ScopedLock lock (stateLock);
            // A superseded press cannot open a journal with the next source's context.
            if (bSelected.load (std::memory_order_acquire)
                && normalSelectionGeneration.load (std::memory_order_acquire) == generation)
                beginAuditionEventSession (baseline);
        }
        return result;
    }

    void RuntimeV2Controller::selectA (bool allowFade, bool explicitPress) noexcept
    {
        bool wasSelected;
        const auto aBaseline = aAudibleConfirmations.load (std::memory_order_acquire);
        {
            const juce::ScopedLock lock (stateLock);
            cancelVReaderSwapLocked();
            normalSelectionGeneration.fetch_add (1, std::memory_order_acq_rel);
            if (blind.ongoing()) { endBlind(); return; }
            wasSelected = bSelected.exchange (false, std::memory_order_acq_rel);
        }
        const bool fade = allowFade && wasSelected && normalAudible.load (std::memory_order_acquire)
            && ready.load (std::memory_order_acquire) && latestPlaying.load (std::memory_order_acquire);
        if (fade)
        {
            const auto token = activeOutputGateToken.load (std::memory_order_acquire);
            explicitAReturnToken.store (explicitPress ? token : 0, std::memory_order_release);
            normalReturnToken.store (token, std::memory_order_release);
        }
        else if (const auto token = normalReturnToken.load (std::memory_order_acquire);
                 allowFade && token && ready.load (std::memory_order_acquire) && latestPlaying.load (std::memory_order_acquire))
        {
            // The explicit A press owns only this already-started return.
            if (explicitPress) explicitAReturnToken.store (token, std::memory_order_release);
            return;
        }
        else { normalReturnToken.store (0, std::memory_order_release); activeAuditionEpoch.store (0, std::memory_order_release); }
        const bool deferredReturn = auditionReturnPending.exchange (
            false, std::memory_order_acq_rel);
        const auto deferredRelease = normalGateReleasePendingToken.exchange (
            0, std::memory_order_acq_rel);
        if (wasSelected || deferredReturn)
            requestAuditionReturnEvent (aBaseline);
        if (!fade && !normalReturnToken.load (std::memory_order_acquire))
            releaseActiveOutputGate();
        else
            releaseOutputGate (deferredRelease);
    }
}
