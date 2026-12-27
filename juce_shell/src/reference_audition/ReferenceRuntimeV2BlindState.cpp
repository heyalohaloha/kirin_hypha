#include "ReferenceRuntimeV2Blind.h"
#include "ReferencePeakCeiling.h"

#include <algorithm>
#include <array>
#include <cmath>

#include <juce_cryptography/juce_cryptography.h>

namespace hypha::reference_audition
{
    namespace
    {
        char hexDigit (std::uint8_t value) noexcept
        {
            return "0123456789abcdef"[value & 0x0fu];
        }

        juce::String lowercaseHex (const std::uint8_t* bytes, size_t count)
        {
            juce::String result;
            result.preallocateBytes (static_cast<size_t> (count * 2 + 1));
            for (size_t index = 0; index < count; ++index)
            {
                result += juce::String::charToString (hexDigit (bytes[index] >> 4u));
                result += juce::String::charToString (hexDigit (bytes[index]));
            }
            return result;
        }

        juce::String uuidV4 (std::array<std::uint8_t, 16> bytes)
        {
            bytes[6] = static_cast<std::uint8_t> ((bytes[6] & 0x0fu) | 0x40u);
            bytes[8] = static_cast<std::uint8_t> ((bytes[8] & 0x3fu) | 0x80u);
            const auto hex = lowercaseHex (bytes.data(), bytes.size());
            return hex.substring (0, 8) + "-" + hex.substring (8, 12) + "-"
                 + hex.substring (12, 16) + "-" + hex.substring (16, 20) + "-"
                 + hex.substring (20);
        }

        juce::String assignmentCommitment (const juce::String& trialId,
                                            const juce::String& nonce,
                                            bool stimulusOneIsB)
        {
            const auto first = stimulusOneIsB ? "b" : "a";
            const auto second = stimulusOneIsB ? "a" : "b";
            const auto preimage = "{\"nonce\":\"" + nonce
                + "\",\"stimulus_1\":\"" + first
                + "\",\"stimulus_2\":\"" + second
                + "\",\"trial_id\":\"" + trialId + "\"}";
            juce::MemoryBlock committed;
            constexpr char domain[] = "kirin_reference_assignment_v1";
            committed.append (domain, sizeof (domain) - 1);
            const std::uint8_t separator = 0;
            committed.append (&separator, sizeof (separator));
            committed.append (preimage.toRawUTF8(), preimage.getNumBytesAsUTF8());
            return juce::SHA256 (committed).toHexString();
        }
    }

    RuntimeV2BlindCommitment createRuntimeV2BlindCommitment()
    {
        std::array<std::uint8_t, 49> random {};
        secureRandomBytes (random.data(), random.size());
        RuntimeV2BlindCommitment result;
        result.stimulusOneIsB = (random[0] & 1u) != 0u;
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        if (nextBlindSideForTest >= 0)
        {
            result.stimulusOneIsB = nextBlindSideForTest != 0;
            nextBlindSideForTest = -1;
        }
       #endif
        std::array<std::uint8_t, 16> trialBytes {};
        std::copy_n (random.begin() + 1, trialBytes.size(), trialBytes.begin());
        result.trialId = uuidV4 (trialBytes);
        result.nonceHex = lowercaseHex (random.data() + 17, 32);
        result.commitmentSha256 = assignmentCommitment (
            result.trialId, result.nonceHex, result.stimulusOneIsB);
        return result;
    }

    RuntimeV2BlindGainPlan planRuntimeV2BlindGain (
        double pairedLoudnessDeltaDb, double aCueTruePeakDbtp,
        double bCueTruePeakDbtp, bool converted, double originalPeakDbtp) noexcept
    {
        RuntimeV2BlindGainPlan result;
        if (! std::isfinite (pairedLoudnessDeltaDb)
            || ! std::isfinite (aCueTruePeakDbtp)
            || ! std::isfinite (bCueTruePeakDbtp))
            return result;
        const auto original=converted&&std::isfinite(originalPeakDbtp)?originalPeakDbtp:bCueTruePeakDbtp;
        result.preservedPeakCeilingDbtp = referencePeakCeiling(original,aCueTruePeakDbtp,converted);
        result.bGainDb = pairedLoudnessDeltaDb;
        if (result.bGainDb > 0.0
            && (std::max(original,bCueTruePeakDbtp) + result.bGainDb
                > result.preservedPeakCeilingDbtp + 1.0e-9))
        {
            result.requiredAAttenuationDb = result.bGainDb;
            result.lowerAApprovalRequired = true;
        }
        return result;
    }

    void RuntimeV2Blind::resetSession() noexcept
    {
        rtSourceBlend = 0.0f;
        rtSourceGainFrames = 0;
        stimulusRequest.store (0, std::memory_order_relaxed);
        activeStimulus.store (0, std::memory_order_relaxed);
        answeredStimulus.store (0, std::memory_order_relaxed);
        confirmedSequence.store (0, std::memory_order_relaxed);
        callbackSequence.store (0, std::memory_order_relaxed);
        firstCallbackSequence.store (0, std::memory_order_relaxed);
        lastCallbackSequence.store (0, std::memory_order_relaxed);
        stimulusOneFrames.store (0, std::memory_order_relaxed);
        stimulusTwoFrames.store (0, std::memory_order_relaxed);
        stimulusOneSwitches.store (0, std::memory_order_relaxed);
        stimulusTwoSwitches.store (0, std::memory_order_relaxed);
    }

    BlindPhase RuntimeV2Blind::publicPhase (int state) noexcept
    {
        if (state == armed) return BlindPhase::starting;
        if (state == active) return BlindPhase::active;
        if (state == revealed) return BlindPhase::revealed;
        if (state == invalidated) return BlindPhase::invalidated;
        return BlindPhase::inactive;
    }

    RuntimeV2BlindSnapshot RuntimeV2Blind::snapshot() const
    {
        RuntimeV2BlindSnapshot result;
        snapshotReadersInFlight.fetch_add (1, std::memory_order_acq_rel);
        const auto state = lifecycle.load (std::memory_order_acquire);
        if (state == preparing)
        {
            snapshotReadersInFlight.fetch_sub (1, std::memory_order_release);
            return result;
        }
        result.phase = (attenuationHoldActive.load (std::memory_order_acquire)
                        && state != armed && state != active && state != revealed)
            || state == returnRequested || state == normalConfirmed
            ? BlindPhase::invalidated : publicPhase (state);
        result.wholeSong = wholeSong;
        result.wholeSourceFrames = wholeSourceFrames;
        result.alignmentCorrelation = alignmentCorrelation;
        result.alignmentSpreadSamples = alignmentSpreadSamples;
        result.eligible = state == prepared || state == approvalRequired || state == armed
                       || state == active || state == revealed;
        result.lowerAApprovalRequired = state == approvalRequired;
        result.attenuationHeld = attenuationHoldActive.load (std::memory_order_acquire);
        result.requiredAAttenuationDb = requiredAAttenuationDb;
        result.calibrationGeneration = calibrationSerial;
        result.activeStimulus = activeStimulus.load (std::memory_order_acquire);
        const auto requested = static_cast<int> (stimulusRequest.load (std::memory_order_acquire) & 3);
        result.pendingStimulus = state == armed || result.activeStimulus == requested
            ? 0 : requested;
        result.answeredStimulus = answeredStimulus.load (std::memory_order_acquire);
        result.revealedStimulusOneSide = state == revealed ? sideForStimulus (1) : -1;
        result.aGainDb = aGainDb;
        result.bGainDb = bGainDb;
        result.aCueTruePeakDbtp = aCueTruePeakDbtp;
        result.bCueTruePeakDbtp = bCueTruePeakDbtp;
        result.pairedLoudnessDeltaDb = pairedLoudnessDeltaDb;
        result.preservedPeakCeilingDbtp = preservedPeakCeilingDbtp;
        result.pairedBlockCount = pairedBlockCount;
        result.aStartSample = aStartSample;
        result.aEndSample = aStartSample + frameCount;
        result.bStartSample = bStartSample;
        result.bEndSample = bEndSample;
        result.aSampleRateHz = sampleRateHz;
        result.bSampleRateHz = bSampleRateHz;
        result.channels = channels;
        result.dawRevisionId = dawRevisionId;
        result.aCuePcmSha256 = aCuePcmSha256;
        result.bCuePcmSha256 = bCuePcmSha256;
        result.stimulusOneAudibleFrames = stimulusOneFrames.load (std::memory_order_acquire);
        result.stimulusTwoAudibleFrames = stimulusTwoFrames.load (std::memory_order_acquire);
        result.stimulusOneConfirmedSwitches = stimulusOneSwitches.load (std::memory_order_acquire);
        result.stimulusTwoConfirmedSwitches = stimulusTwoSwitches.load (std::memory_order_acquire);
        result.firstCallbackSequence = firstCallbackSequence.load (std::memory_order_acquire);
        result.lastCallbackSequence = lastCallbackSequence.load (std::memory_order_acquire);
        if (state == armed || state == active || state == revealed
            || state == invalidated || state == returnRequested
            || state == normalConfirmed)
            result.sessionSequence = sessionSequence.load (std::memory_order_acquire);
        if (state == armed || state == active || state == revealed)
        {
            result.trialId = trialId;
            result.assignmentCommitmentSha256 = assignmentCommitmentSha256;
        }
        if (state == revealed)
            result.revealedNonceHex = assignmentNonceHex;
        result.rejectionCode = rejectionCode;
        snapshotReadersInFlight.fetch_sub (1, std::memory_order_release);
        return result;
    }

    bool RuntimeV2Blind::ongoing() const noexcept
    {
        const auto state = lifecycle.load (std::memory_order_acquire);
        return state == armed || state == active || state == revealed
            || state == returnRequested || state == normalConfirmed
            || normalReturnRequired.load (std::memory_order_acquire)
            || attenuationHoldActive.load (std::memory_order_acquire);
    }

    bool RuntimeV2Blind::engaged() const noexcept
    {
        return ongoing() || lifecycle.load (std::memory_order_acquire) == invalidated;
    }

    bool RuntimeV2Blind::listening() const noexcept
    {
        const auto state = lifecycle.load (std::memory_order_acquire);
        return state == active || state == revealed;
    }

    bool RuntimeV2Blind::auditioning() const noexcept
    {
        const auto state = lifecycle.load (std::memory_order_acquire);
        return state == armed || state == active || state == revealed;
    }

    bool RuntimeV2Blind::matchesAuditionEpoch (std::uint64_t epoch) const noexcept
    {
        const auto identity = activeSessionIdentity();
        return identity.valid() && identity.auditionEpoch == epoch;
    }

    bool RuntimeV2Blind::renewAuditionEpoch (ReferenceSessionIdentity expected, std::uint64_t epoch) noexcept
    {
        const auto now = activeSessionIdentity();
        if (!epoch || !auditioning() || !now.valid() || now.sequence != expected.sequence
            || now.outputGateToken != expected.outputGateToken || now.auditionEpoch != expected.auditionEpoch)
            return false;
        auto old = expected.auditionEpoch;
        return sessionAuditionEpoch.compare_exchange_strong (old, epoch, std::memory_order_seq_cst)
            && sessionSequence.load (std::memory_order_seq_cst) == expected.sequence && auditioning();
    }

    std::uint64_t RuntimeV2Blind::activeOutputGateToken() const noexcept
    {
        return activeSessionIdentity().outputGateToken;
    }

    ReferenceSessionIdentity RuntimeV2Blind::activeSessionIdentity() const noexcept
    {
        const auto state = lifecycle.load (std::memory_order_acquire);
        if (state != armed && state != active && state != revealed
            && state != invalidated && state != returnRequested
            && state != normalConfirmed)
            return {};

        ReferenceSessionIdentity identity;
        identity.sequence = sessionSequence.load (std::memory_order_seq_cst);
        if (identity.sequence == 0)
            return {};
        identity.auditionEpoch = sessionAuditionEpoch.load (std::memory_order_seq_cst);
        identity.outputGateToken = sessionOutputGateToken.load (std::memory_order_seq_cst);
        if (sessionSequence.load (std::memory_order_seq_cst) != identity.sequence
            || lifecycle.load (std::memory_order_acquire) != state)
            return {};
        return identity;
    }

    bool RuntimeV2Blind::holdingAttenuation() const noexcept
    {
        return attenuationHoldActive.load (std::memory_order_acquire);
    }
}
