#include "ReferenceRuntimeV2Blind.h"

namespace hypha::reference_audition
{
    void RuntimeV2Blind::publishSessionIdentity (
        std::uint64_t sequence, std::uint64_t auditionEpoch,
        std::uint64_t outputGateToken) noexcept
    {
        // The sequence is the publication word. Sequential consistency keeps readers from
        // accepting epoch/token values spanning a retired and replacement session.
        sessionAuditionEpoch.store (auditionEpoch, std::memory_order_seq_cst);
        sessionOutputGateToken.store (outputGateToken, std::memory_order_seq_cst);
        sessionSequence.store (sequence, std::memory_order_seq_cst);
    }

    void RuntimeV2Blind::clearSessionIdentity() noexcept
    {
        // Withdraw the publication word before clearing its fields. A reader that overlaps
        // this transition must observe either one complete identity or no identity.
        sessionSequence.store (0, std::memory_order_seq_cst);
        sessionAuditionEpoch.store (0, std::memory_order_seq_cst);
        sessionOutputGateToken.store (0, std::memory_order_seq_cst);
    }

    bool RuntimeV2Blind::enterPreparation() noexcept
    {
        if (attenuationHoldActive.load (std::memory_order_acquire)
            || normalReturnRequired.load (std::memory_order_acquire))
            return false;
        auto previous = lifecycle.load (std::memory_order_acquire);
        while (previous != armed && previous != active && previous != revealed
               && previous != preparing && previous != returnRequested
               && previous != normalConfirmed)
        {
            if (lifecycle.compare_exchange_weak (previous, preparing,
                                                 std::memory_order_acq_rel))
            {
                while (callbacksInFlight.load (std::memory_order_acquire) != 0
                       || snapshotReadersInFlight.load (std::memory_order_acquire) != 0)
                    juce::Thread::yield();
                if (attenuationHoldActive.load (std::memory_order_acquire)
                    || normalReturnRequired.load (std::memory_order_acquire))
                {
                    int expected = preparing;
                    lifecycle.compare_exchange_strong (expected, previous,
                                                        std::memory_order_acq_rel);
                    return false;
                }
                return lifecycle.load (std::memory_order_acquire) == preparing;
            }
        }
        return false;
    }

    bool RuntimeV2Blind::start (bool approveLowerA) noexcept
    {
        return startSession (approveLowerA, 1, 0);
    }

    bool RuntimeV2Blind::startSession (bool approveLowerA,
                                       std::uint64_t auditionEpoch,
                                       std::uint64_t outputGateToken, ReferenceBlindApproval expected) noexcept
    {
        if (auditionEpoch == 0)
            return false;
        int previous = approveLowerA ? approvalRequired : prepared;
        if (! lifecycle.compare_exchange_strong (previous, preparing,
                                                  std::memory_order_acq_rel))
            return false;
        while (snapshotReadersInFlight.load (std::memory_order_acquire) != 0)
            juce::Thread::yield();
        if (approveLowerA)
        {
            if (expected.valid() && !(expected == ReferenceBlindApproval { calibrationSerial, requiredAAttenuationDb }))
            {
                int preparingState = preparing;
                lifecycle.compare_exchange_strong (preparingState, previous, std::memory_order_acq_rel);
                return false;
            }
            aGainDb = -requiredAAttenuationDb;
            bGainDb = 0.0;
        }
        normalReturnRequired.store (false, std::memory_order_release);
        resetSession();
        pendingNormalBlend.store (-1.0f, std::memory_order_release);
        try
        {
            const auto commitment = createRuntimeV2BlindCommitment();
            trialId = commitment.trialId;
            assignmentNonceHex = commitment.nonceHex;
            assignmentCommitmentSha256 = commitment.commitmentSha256;
            stimulusOneIsB.store (commitment.stimulusOneIsB, std::memory_order_relaxed);
        }
        catch (...)
        {
            restorePreparedGain();
            int preparingState = preparing;
            lifecycle.compare_exchange_strong (preparingState, previous,
                                                std::memory_order_acq_rel);
            return false;
        }
        auto sequence = nextSessionSequence.fetch_add (1, std::memory_order_acq_rel);
        if (sequence == 0)
            sequence = nextSessionSequence.fetch_add (1, std::memory_order_acq_rel);
        publishSessionIdentity (sequence, auditionEpoch, outputGateToken);
        returnLifecycle.store (requiredAAttenuationDb > 0.0
                                   ? approvalRequired : prepared,
                               std::memory_order_relaxed);
        requestedStimulus.store (1, std::memory_order_relaxed);
        requestSequence.store (1, std::memory_order_release);
        int preparingState = preparing;
        if (lifecycle.compare_exchange_strong (preparingState, armed,
                                               std::memory_order_acq_rel))
            return true;
        clearSessionIdentity();
        return false;
    }

    bool RuntimeV2Blind::cancelUnheardStart() noexcept
    {
        ReferenceSessionRetirement ignored;
        return cancelUnheardStart (ignored);
    }

    bool RuntimeV2Blind::cancelUnheardStart (
        ReferenceSessionRetirement& retirement) noexcept
    {
        if (attenuationHoldActive.load (std::memory_order_acquire)
            || normalReturnRequired.load (std::memory_order_acquire)
            || callbackSequence.load (std::memory_order_acquire) != 0)
            return false;
        auto previous = lifecycle.load (std::memory_order_acquire);
        while (previous == armed || previous == active || previous == invalidated)
            if (lifecycle.compare_exchange_weak (previous, preparing,
                                                 std::memory_order_acq_rel))
            {
                while (callbacksInFlight.load (std::memory_order_acquire) != 0
                       || snapshotReadersInFlight.load (std::memory_order_acquire) != 0)
                    juce::Thread::yield();
                if (attenuationHoldActive.load (std::memory_order_acquire)
                    || normalReturnRequired.load (std::memory_order_acquire)
                    || callbackSequence.load (std::memory_order_acquire) != 0)
                {
                    lifecycle.store (invalidated, std::memory_order_release);
                    return false;
                }
                const auto target = requiredAAttenuationDb > 0.0
                    ? approvalRequired : prepared;
                retirement.sequence = sessionSequence.load (std::memory_order_relaxed);
                retirement.outputGateToken = sessionOutputGateToken.load (
                    std::memory_order_relaxed);
                restorePreparedGain();
                resetSession();
                clearSessionIdentity();
                lifecycle.store (target, std::memory_order_release);
                return true;
            }
        return false;
    }

    void RuntimeV2Blind::end() noexcept
    {
        auto previous = lifecycle.load (std::memory_order_acquire);
        if (previous == returnRequested || previous == normalConfirmed)
            return;
        if ((previous == armed || previous == active || previous == revealed
             || previous == invalidated)
            && cancelUnheardStart())
            return;
        previous = lifecycle.load (std::memory_order_acquire);
        if (previous != armed && previous != active && previous != revealed
            && previous != invalidated
            && ! attenuationHoldActive.load (std::memory_order_acquire))
        {
            resetSession();
            return;
        }

        const auto target = previous == invalidated
            ? returnLifecycle.load (std::memory_order_acquire)
            : previous == unavailable ? unavailable
            : requiredAAttenuationDb > 0.0 ? approvalRequired : prepared;
        returnLifecycle.store (target, std::memory_order_release);
        while (previous != preparing && previous != returnRequested
               && previous != normalConfirmed)
            if (lifecycle.compare_exchange_weak (previous, returnRequested,
                                                 std::memory_order_acq_rel))
                return;
    }

    bool RuntimeV2Blind::completeNormalReturn() noexcept
    {
        ReferenceSessionRetirement ignored;
        return completeNormalReturn (ignored);
    }

    bool RuntimeV2Blind::completeNormalReturn (
        ReferenceSessionRetirement& retirement) noexcept
    {
        int expected = normalConfirmed;
        if (! lifecycle.compare_exchange_strong (expected, preparing,
                                                  std::memory_order_acq_rel))
            return false;
        while (callbacksInFlight.load (std::memory_order_acquire) != 0
               || snapshotReadersInFlight.load (std::memory_order_acquire) != 0)
            juce::Thread::yield();
        attenuationHoldActive.store (false, std::memory_order_release);
        normalReturnRequired.store (false, std::memory_order_release);
        heldALinearGain.store (1.0f, std::memory_order_relaxed);
        const auto target = returnLifecycle.exchange (unavailable,
                                                      std::memory_order_acq_rel);
        retirement.sequence = sessionSequence.load (std::memory_order_relaxed);
        retirement.outputGateToken = sessionOutputGateToken.load (
            std::memory_order_relaxed);
        if (target == approvalRequired) restorePreparedGain();
        resetSession();
        clearSessionIdentity();
        int preparingState = preparing;
        lifecycle.compare_exchange_strong (preparingState, target,
                                            std::memory_order_release);
        return true;
    }

    void RuntimeV2Blind::restorePreparedGain() noexcept
    {
        if (requiredAAttenuationDb <= 0.0)
            return;
        aGainDb = 0.0;
        bGainDb = requiredAAttenuationDb;
    }

    void RuntimeV2Blind::forceClearAfterAudioStopped() noexcept
    {
        lifecycle.store (preparing, std::memory_order_release);
        while (callbacksInFlight.load (std::memory_order_acquire) != 0
               || snapshotReadersInFlight.load (std::memory_order_acquire) != 0)
            juce::Thread::yield();
        heldALinearGain.store (1.0f, std::memory_order_relaxed);
        attenuationHoldActive.store (false, std::memory_order_release);
        normalReturnRequired.store (false, std::memory_order_release);
        returnLifecycle.store (unavailable, std::memory_order_release);
        resetSession();
        clearSessionIdentity();
        lifecycle.store (unavailable, std::memory_order_release);
    }

    void RuntimeV2Blind::invalidate() noexcept
    {
        int state = armed;
        if (! lifecycle.compare_exchange_strong (state, invalidated,
                                                  std::memory_order_acq_rel))
        {
            state = active;
            if (! lifecycle.compare_exchange_strong (state, invalidated,
                                                      std::memory_order_acq_rel))
            {
                state = revealed;
                lifecycle.compare_exchange_strong (state, invalidated,
                                                    std::memory_order_acq_rel);
            }
        }
    }

    void RuntimeV2Blind::clear() noexcept
    {
        auto previous = lifecycle.load (std::memory_order_acquire);
        for (;;)
        {
            if (previous == preparing || previous == returnRequested
                || previous == normalConfirmed)
                return;
            if (lifecycle.compare_exchange_weak (previous, preparing,
                                                 std::memory_order_acq_rel))
                break;
        }
        while (callbacksInFlight.load (std::memory_order_acquire) != 0
               || snapshotReadersInFlight.load (std::memory_order_acquire) != 0)
            juce::Thread::yield();
        if (attenuationHoldActive.load (std::memory_order_acquire)
            || normalReturnRequired.load (std::memory_order_acquire)
            || callbackSequence.load (std::memory_order_acquire) != 0)
        {
            returnLifecycle.store (unavailable, std::memory_order_release);
            lifecycle.store (invalidated, std::memory_order_release);
            return;
        }
        resetSession();
        clearSessionIdentity();
        lifecycle.store (unavailable, std::memory_order_release);
    }

    void RuntimeV2Blind::loseAudibleConfirmation() noexcept
    {
        activeStimulus.store (0, std::memory_order_release);
        confirmedSequence.store (0, std::memory_order_release);
    }
}
