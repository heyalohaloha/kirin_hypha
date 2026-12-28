#include "ReferenceRuntimeV2Controller.h"
#include "ReferenceCopyCorrespondence.h"
#include "ReferenceObservationTestHook.h"

#include <cmath>
#include <limits>

namespace hypha::reference_audition
{
    namespace
    {
        bool checkedAdd (std::int64_t left, std::int64_t right,
                         std::int64_t& result) noexcept
        {
            if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right)
                || (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right))
                return false;
            result = left + right;
            return true;
        }

        bool checkedSubtract (std::int64_t left, std::int64_t right,
                              std::int64_t& result) noexcept
        {
            if ((right < 0 && left > std::numeric_limits<std::int64_t>::max() + right)
                || (right > 0 && left < std::numeric_limits<std::int64_t>::min() + right))
                return false;
            result = left - right;
            return true;
        }

        std::int64_t positiveModulo (std::int64_t value,
                                     std::int64_t modulus) noexcept
        {
            const auto remainder = value % modulus;
            return remainder < 0 ? remainder + modulus : remainder;
        }

        std::int64_t wrappedDifference (std::int64_t value, std::int64_t origin,
                                        std::int64_t modulus) noexcept
        {
            const auto valueRemainder = positiveModulo (value, modulus);
            const auto originRemainder = positiveModulo (origin, modulus);
            return valueRemainder >= originRemainder
                ? valueRemainder - originRemainder
                : modulus - (originRemainder - valueRemainder);
        }
    }

    void RuntimeV2Controller::observeTransport (std::int64_t hostPosition,
                                                bool positionValid,
                                                bool playing) noexcept
    {
        if (versionComparison)
        {
            rtObservationEpoch += 2;
            rtObservationPending = true;
            inputObservationGeneration.store (rtObservationEpoch - 1, std::memory_order_seq_cst);
        }
        latestPlaying.store (playing, std::memory_order_release);
        latestPositionValid.store (positionValid, std::memory_order_release);
        transportHeartbeat.fetch_add (1, std::memory_order_release);
        if (! positionValid)
            return;
        latestHostPosition.store (hostPosition, std::memory_order_release);
        KIRIN_REFERENCE_POSITION_FOR_TEST (this);
        const auto sourcePosition = mappedSourcePosition (hostPosition);
        if (sourcePosition >= 0)
            currentPages().request (sourcePosition);
        else if (restartsAtCueStart())
            currentPages().request (cueStart.load (std::memory_order_acquire));  // 押せば Cue の頭から鳴らし直すので先に読む
    }

    void RuntimeV2Controller::setContentObservationEnabled (bool enabled) noexcept
    { setContentObservationDemand (1, enabled); }

    void RuntimeV2Controller::setQueuedContentObservationEnabled (bool enabled) noexcept
    {
        if (!enabled)
        {
            const juce::ScopedLock lock (stateLock);
            pressGeneration = 0;
            pressRestoresHeld = false;
        }
        setContentObservationDemand (2, enabled);
    }

    void RuntimeV2Controller::setContentObservationDemand (unsigned bit, bool enabled) noexcept
    {
        const auto before = enabled ? contentObservationDemands.fetch_or (bit, std::memory_order_acq_rel)
                                    : contentObservationDemands.fetch_and (~bit, std::memory_order_acq_rel);
        if (((before & bit) != 0) == enabled) return;
        if (enabled && before == 0) contentRefreshRequested.store (true, std::memory_order_release);
        notify();
    }

    void RuntimeV2Controller::observeAInput (const juce::AudioBuffer<float>& input,
                                             std::int64_t hostPosition,
                                             bool positionValid,
                                             bool playing,
                                             bool auditionAllowed, bool confirmAudible) noexcept
    {
        if (versionComparison && !rtObservationPending)
        {
            rtObservationEpoch += 2;
            inputObservationGeneration.store (rtObservationEpoch - 1, std::memory_order_seq_cst);
        }
        aCapture.observe (input, hostPosition, positionValid, playing,
                          auditionAllowed && (!versionComparison || contentObservationDemands.load (std::memory_order_acquire) != 0
                              || bSelected.load (std::memory_order_acquire) || blind.ongoing()) && (versionComparison
                              || (! bSelected.load (std::memory_order_acquire) && ! blind.ongoing())),
                          versionComparison && captureTrace.enabled.load (std::memory_order_acquire) ? &captureTrace : nullptr);
        if (confirmAudible && auditionAllowed && playing && positionValid && input.getNumSamples() > 0
            && ! bSelected.load (std::memory_order_acquire) && !normalReturnToken.load (std::memory_order_acquire) && ! blind.ongoing())
            aAudibleConfirmations.fetch_add (1, std::memory_order_release);
        if (versionComparison)
        {
            versionBlockFrames.store (input.getNumSamples(), std::memory_order_relaxed);
            rtObservationPending = false;
            if (latestPositionValid.load (std::memory_order_relaxed) == positionValid
                && latestPlaying.load (std::memory_order_relaxed) == playing
                && (!positionValid || latestHostPosition.load (std::memory_order_relaxed) == hostPosition))
                inputObservationGeneration.store (rtObservationEpoch, std::memory_order_release);
        }
    }

    std::int64_t NormalPath::position (std::int64_t hostPosition, bool wholeVersion) const noexcept
    {
        std::int64_t result = wholeVersion ? std::numeric_limits<std::int64_t>::min() : -1;
        if (end > start)
        {
            if (loops)
            {
                const auto length = end - start;
                if (locked)
                    result = start + wrappedDifference (hostPosition, start, length);
                else
                {
                    const auto hostOffset = wrappedDifference (hostPosition, hostAnchor, length);
                    const auto sourceOffset = wrappedDifference (sourceAnchor, start, length);
                    const auto offset = hostOffset >= length - sourceOffset
                        ? hostOffset - (length - sourceOffset)
                        : sourceOffset + hostOffset;
                    result = start + offset;
                }
            }
            else if (locked)
            {
                std::int64_t shifted = 0;
                result = checkedAdd (hostPosition, offset, shifted) && shifted >= start && shifted < end ? shifted : -1;
            }
            else
            {
                std::int64_t delta = 0;
                std::int64_t mapped = 0;
                if (sourceAnchor >= start && sourceAnchor < end
                    && checkedSubtract (hostPosition, hostAnchor, delta)
                    && checkedAdd (sourceAnchor, delta, mapped)
                    && (wholeVersion || (mapped >= start && mapped < end)))
                    result = mapped;
            }
        }
        return result;
    }

    std::int64_t NormalPath::looped (std::int64_t hostPosition) const noexcept
    {
        std::int64_t delta = 0, origin = 0;
        if (end > start && sourceAnchor >= start && sourceAnchor < end
            && checkedSubtract (hostPosition, hostAnchor, delta)
            && checkedAdd (sourceAnchor - start, delta, origin))
            return start + positiveModulo (origin, end - start);
        return -1;
    }

    bool RuntimeV2Controller::readNormalPath (NormalPath& path) const noexcept
    {
        const auto generation = mappingGeneration.load (std::memory_order_acquire);
        if ((generation & 1u) != 0)
            return false;
        path.start = cueStart.load (std::memory_order_relaxed);
        path.end = cueEnd.load (std::memory_order_relaxed);
        path.locked = sampleLocked.load (std::memory_order_relaxed);
        path.loops = cueLoops.load (std::memory_order_relaxed);
        path.hostAnchor = bHostAnchor.load (std::memory_order_relaxed);
        path.sourceAnchor = bSourceAnchor.load (std::memory_order_relaxed);
        path.pages = activePages.load (std::memory_order_acquire);
        path.pageGeneration = path.pages->openGeneration();
        path.offset = 0;
        // FOLLOW A（B・C）：区間の代わりに曲全体を、A の位置＋手のずらしで鳴らす。曲の長さは開いた面の長さ。
        if (! versionComparison && followA.load (std::memory_order_relaxed))
        {
            path.start = 0; path.end = path.pages->lengthInSamples();
            path.loops = false; path.locked = true;
            path.offset = followOffset.load (std::memory_order_relaxed);
        }
        path.gain = bLinearGain.load (std::memory_order_acquire);
        path.switchSerial = normalSwitchSerial.load (std::memory_order_acquire);
        path.mapping = generation;
        path.valid = mappingGeneration.load (std::memory_order_acquire) == generation;
        return path.valid;
    }

    std::int64_t RuntimeV2Controller::mappedSourcePosition (
        std::int64_t hostPosition) const noexcept
    {
        // This position is a candidate, not renewed acoustic proof. For the copy
        // profile, renderSelectedB verifies current PCM before accepting output.
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            NormalPath path;
            if (readNormalPath (path)) return path.position (hostPosition, versionComparison);
        }
        return versionComparison ? std::numeric_limits<std::int64_t>::min() : -1;
    }

    bool RuntimeV2Controller::restartsAtCueStart() const noexcept
    {
        return ! versionComparison && ! sampleLocked.load (std::memory_order_acquire)
            && ! followA.load (std::memory_order_acquire) && ! cueLoops.load (std::memory_order_acquire)
            && cueEnd.load (std::memory_order_acquire) > cueStart.load (std::memory_order_acquire);
    }

    bool RuntimeV2Controller::restartCueAtPlayhead (std::int64_t hostPosition) noexcept
    {
        const juce::ScopedLock lock (mappingWriteLock);
        if (! restartsAtCueStart() || mappedSourcePosition (hostPosition) >= 0)
            return false;
        mappingGeneration.fetch_add (1, std::memory_order_acq_rel);
        bHostAnchor.store (hostPosition, std::memory_order_relaxed);
        bSourceAnchor.store (cueStart.load (std::memory_order_relaxed), std::memory_order_relaxed);
        mappingGeneration.fetch_add (1, std::memory_order_release);
        return true;
    }

    bool RuntimeV2Controller::startBlind (double aIntegratedLoudness,
                                          double aMaximumTruePeakDbtp, BlindRejectStage* stage) noexcept
    {
        juce::ignoreUnused (aMaximumTruePeakDbtp);
        return startBlindWithApproval (aIntegratedLoudness, false, stage);
    }

    bool RuntimeV2Controller::approveBlindLowerAAndStart (
        double aIntegratedLoudness, double aMaximumTruePeakDbtp) noexcept
    {
        juce::ignoreUnused (aMaximumTruePeakDbtp);
        return startBlindWithApproval (aIntegratedLoudness, true);
    }

    bool RuntimeV2Controller::startBlindWithApproval (
        double aIntegratedLoudness, bool approveLowerA, BlindRejectStage* stage, ReferenceBlindApproval approval,
        bool inheritNormalGate) noexcept
    {
        if (stage != nullptr) *stage = BlindRejectStage::none;
        const auto reject = [stage] (BlindRejectStage cause) noexcept {
            if (stage != nullptr) *stage = cause;
            return false;
        };
        const auto currentProof = [&]() noexcept {
            return referenceCopyProofCurrent (versionComparison, copyCorrespondence.load (std::memory_order_acquire),
                contentMappingContinuity.load (std::memory_order_acquire), aCapture.continuity());
        };
        const auto transport = [&]() noexcept {
            if (!latestPlaying.load (std::memory_order_acquire)) return BlindRejectStage::transport;
            if (!latestPositionValid.load (std::memory_order_acquire)) return BlindRejectStage::position;
            if (versionComparison)
            {
                const auto mapped = mappedSourcePosition (latestHostPosition.load (std::memory_order_acquire));
                if (mapped == std::numeric_limits<std::int64_t>::min()) return BlindRejectStage::position;
                const auto length = currentPages().lengthInSamples();
                if (length <= 0) return BlindRejectStage::ready;
                if (mapped < 0 || mapped >= length) return BlindRejectStage::outside;
            }
            return BlindRejectStage::none;
        };
        if (const auto why = transport(); why != BlindRejectStage::none) return reject (why);
        normalSelectionGeneration.fetch_add (1, std::memory_order_acq_rel);
        if (! ready.load (std::memory_order_acquire)) return reject (BlindRejectStage::ready);
        if (revokeAfterFade.load (std::memory_order_acquire)) return reject (BlindRejectStage::revoked);
        if (! currentProof()) return reject (BlindRejectStage::proof);
        const bool selected = bSelected.load (std::memory_order_acquire);
        if (selected != inheritNormalGate || blind.ongoing()) return reject (BlindRejectStage::occupied);
        const auto epoch = auditionEpoch.load (std::memory_order_acquire);
        // A live Version retains its existing gate throughout provisional START.
        // Its callback can still return to A on safety loss; publication checks that token again.
        const auto gateToken = inheritNormalGate ? activeOutputGateToken.load (std::memory_order_acquire) : acquireOutputGate();
        if (gateToken == 0) return reject (BlindRejectStage::outputGate);
        if (!inheritNormalGate) normalReturnToken.store (0, std::memory_order_release);
        const auto releaseNewGate = [&] { if (!inheritNormalGate) releaseOutputGate (gateToken); };
        {
            const juce::ScopedLock lock (stateLock);
            if (mayNotBeginLocked()) { releaseNewGate(); return reject (BlindRejectStage::sourceRead); }
        }
        if (versionComparison)
        {
            auto& bank = currentPages();
            const auto opened = bank.tryOpenedPinnedSource();
            if (opened && !opened->owner->hasPrivateCopy() && opened->owner->openedDevice())
            {
                const auto& prior = *opened->owner->openedDevice();
                if (prior.authority->verifiedGeneration.load() > prior.generation)
                    bank.noteReplacement (opened->openGeneration);
            }
        }
        if (const auto why = transport(); why != BlindRejectStage::none)
        { releaseNewGate(); return reject (why); }
        if (! ready.load (std::memory_order_acquire)
            || auditionEpoch.load (std::memory_order_acquire) != epoch
            || ! currentProof()
            || ! blind.startSession (approveLowerA, epoch, gateToken, approval))
        {
            releaseNewGate();
            return reject (BlindRejectStage::startSession);
        }
        const auto transportAfterStart = transport();
        if (transportAfterStart != BlindRejectStage::none || !ready.load (std::memory_order_acquire)
            || auditionEpoch.load (std::memory_order_acquire) != epoch || !currentProof()
            || activeOutputGateToken.load (std::memory_order_acquire) != gateToken)
        {
            ReferenceSessionRetirement retirement;
            if (blind.cancelUnheardStart (retirement)) releaseNewGate();
            else blind.invalidate();
            return reject (transportAfterStart == BlindRejectStage::none
                ? BlindRejectStage::postStartValidation : transportAfterStart);
        }
        if (!inheritNormalGate) bSelected.store (false, std::memory_order_release);
        const auto facts = blind.snapshot(); KIRIN_REFERENCE_PRESS_STEP_FOR_TEST (blindBegan);
        bool publicationStillValid = false, refused = false;
        {
            const juce::ScopedLock lock (stateLock);
            refused = mayNotBeginLocked();
            publicationStillValid = ready.load (std::memory_order_acquire)
                && auditionEpoch.load (std::memory_order_acquire) == epoch && currentProof() && !refused;
            if (publicationStillValid)
            {
                currentSnapshot.aIntegratedLoudness = aIntegratedLoudness + facts.aGainDb;
                currentSnapshot.aMaximumTruePeakDbtp = facts.aCueTruePeakDbtp + facts.aGainDb;
                currentSnapshot.appliedGainDb = facts.bGainDb;
                currentSnapshot.adjustedBIntegratedLoudness = currentSnapshot.aIntegratedLoudness;
                currentSnapshot.adjustedBMaximumTruePeakDbtp = facts.bCueTruePeakDbtp + facts.bGainDb;
                currentSnapshot.loudnessDeltaBMinusA = 0.0;
                currentSnapshot.truePeakDeltaBMinusA = currentSnapshot.adjustedBMaximumTruePeakDbtp
                                                     - currentSnapshot.aMaximumTruePeakDbtp;
                if (facts.wholeSong)
                {
                    currentSnapshot.aIntegratedLoudness = std::numeric_limits<double>::quiet_NaN();
                    currentSnapshot.adjustedBIntegratedLoudness = currentSnapshot.sourceIntegratedLoudness
                        + currentSnapshot.sourceLoudnessOffsetLu + facts.bGainDb;
                    currentSnapshot.loudnessDeltaBMinusA = std::numeric_limits<double>::quiet_NaN();
                }
            }
        }
        if (! publicationStillValid)
        {
            ReferenceSessionRetirement retirement;
            if (blind.cancelUnheardStart (retirement)) releaseNewGate();
            else blind.invalidate();
            return reject (refused ? BlindRejectStage::sourceRead : BlindRejectStage::publication);
        }
        beginBlindEventSession (facts);
        return true;
    }

    bool RuntimeV2Controller::selectBlindStimulus (int stimulus) noexcept
    {
        return latestPlaying.load (std::memory_order_acquire)
            && latestPositionValid.load (std::memory_order_acquire)
            && blind.requestStimulus (stimulus);
    }

    bool RuntimeV2Controller::answerBlind (int stimulus) noexcept
    {
        return !versionBlindWaiting.load (std::memory_order_acquire) && blind.answer (stimulus);
    }

    bool RuntimeV2Controller::revealBlind() noexcept
    {
        if (versionBlindWaiting.load (std::memory_order_acquire) || !blind.reveal()) return false;
        const auto facts = blind.snapshot();
        if (facts.answeredStimulus != 0) completeBlindEventSession (facts);
        return true;
    }

    void RuntimeV2Controller::endBlind() noexcept
    {
        // Blind が無ければ何もしない。REF を離れる・窓を閉じるときにも呼ばれ、聴いている V を止めてはいけない。
        const juce::ScopedLock lock (stateLock);
        // After the Blind lifecycle settled, a normal V may already have published.
        // Check the lifecycle under the same lock as normal selection adoption.
        if (! blind.engaged()) return;
        cancelBlindReattachLocked();
        versionBlindWaiting.store (false, std::memory_order_release);
        ReferenceSessionRetirement cancelled;
        if (blind.cancelUnheardStart (cancelled))
            releaseOutputGate (cancelled.outputGateToken);
        else
            blind.end();
        bSelected.store (false, std::memory_order_release);
    }

    void RuntimeV2Controller::suspendAudition() noexcept
    {
        if (blind.ongoing())
            invalidateBlind();
        else
            selectA (false);
    }

    void RuntimeV2Controller::loseAudibleConfirmation() noexcept
    {
        blind.loseAudibleConfirmation();
    }

    bool RuntimeV2Controller::invalidateOwnerBlind() noexcept
    {
        const juce::ScopedLock lock (stateLock);
        cancelBlindReattachLocked();
        versionBlindWaiting.store (false, std::memory_order_release);
        blind.invalidate();
        ReferenceSessionRetirement retirement;
        if (!blind.cancelUnheardStart (retirement)) return !blind.engaged();
        releaseOutputGate (retirement.outputGateToken);
        return true;
    }

    void RuntimeV2Controller::invalidateBlind() noexcept
    {
        const bool wasOngoing = blind.ongoing();
        blind.invalidate();
        versionBlindWaiting.store (false, std::memory_order_release);
        bSelected.store (false, std::memory_order_release);
        ReferenceSessionRetirement retirement;
        if (wasOngoing && blind.cancelUnheardStart (retirement))
        {
            releaseOutputGate (retirement.outputGateToken);
        }
    }

    // 作業スレッドの A へ切る道（ライブラリが公開を引っ込めた・選択が使えない・音源が確かめられない）。戻す控えも消す：
    // 同じ音が公開し直されても勝手に鳴り直さない（受け取り・読み直しでは役を始めない）。
    void RuntimeV2Controller::failClosedToA (bool libraryVersionOmitted) noexcept
    {
        {
            const juce::ScopedLock lock (stateLock);
            if (heldSelection.valid)
            {
                heldSelection = {};
                if (! versionReattachIntent || ! versionReattachIntent->intent.waiting (
                        requestedSelection.generation, ReferenceVersionReattachIntent::Clock::now()))
                    heldWithdrawn.store (true, std::memory_order_release);
            }
        }
        revokeAuditionPublication();
        if (libraryVersionOmitted && versionBlindWaiting.load (std::memory_order_acquire)
            && blind.auditioning())
        {
            bSelected.store (false, std::memory_order_release);
            return; // The callback can output only the uniformly paused live A.
        }
        if (blind.ongoing())
            invalidateBlind();
        else
            selectA();
    }

    void RuntimeV2Controller::invalidateBlindFromAudioThread() noexcept
    {
        const bool wasOngoing = blind.ongoing();
        blind.invalidate();
        versionBlindWaiting.store (false, std::memory_order_release);
        bSelected.store (false, std::memory_order_release);
        if (wasOngoing && ! blind.ongoing())
        {
            blindGateReleasePendingToken.store (
                blind.activeOutputGateToken(),
                std::memory_order_release);
        }
    }

    void RuntimeV2Controller::failClosedToAFromAudioThread() noexcept
    {
        revokeAuditionPublication(); if (! versionComparison) prepareAgain.store (true, std::memory_order_release);
        if (blind.ongoing())
        {
            invalidateBlindFromAudioThread();
        }
        else
        {
            const auto gateToken = activeOutputGateToken.load (std::memory_order_acquire);
            const bool returning = normalReturnToken.exchange (0, std::memory_order_acq_rel);
            if (bSelected.exchange (false, std::memory_order_acq_rel) || returning)
            {
                activeAuditionEpoch.store (0, std::memory_order_release);
                auditionReturnPending.store (true, std::memory_order_release);
                normalGateReleasePendingToken.store (gateToken, std::memory_order_release);
            }
        }
    }

}
