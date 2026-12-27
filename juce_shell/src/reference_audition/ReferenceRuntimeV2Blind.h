#pragma once
#include <limits>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

#include "ReferenceAuditionController.h"
#include "ReferenceRuntimeACapture.h"
#include "ReferenceSessionTypes.h"
#include "ReferenceRuntimeV2Source.h"

namespace hypha::reference_audition
{
    class AudioPages;
    struct RuntimeContentAlignment;
    struct RuntimeV2BlindGainPlan
    {
        double aGainDb = 0.0;
        double bGainDb = 0.0;
        double preservedPeakCeilingDbtp = -1.0;
        double requiredAAttenuationDb = 0.0;
        bool lowerAApprovalRequired = false;
    };

    RuntimeV2BlindGainPlan planRuntimeV2BlindGain (
        double pairedLoudnessDeltaDb, double aCueTruePeakDbtp,
        double bCueTruePeakDbtp, bool converted = false,
        double originalPeakDbtp = std::numeric_limits<double>::quiet_NaN()) noexcept;

    struct RuntimeV2BlindCommitment
    {
        bool stimulusOneIsB = false;
        juce::String trialId;
        juce::String nonceHex;
        juce::String commitmentSha256;
    };

   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    inline thread_local int nextBlindSideForTest = -1;
   #endif
    RuntimeV2BlindCommitment createRuntimeV2BlindCommitment();

    struct RuntimeV2BlindSnapshot
    {
        BlindPhase phase = BlindPhase::inactive;
        bool wholeSong = false;
        std::int64_t wholeSourceFrames = 0;
        double alignmentCorrelation = 0.0;
        std::int64_t alignmentSpreadSamples = 0;
        bool eligible = false;
        bool lowerAApprovalRequired = false;
        bool attenuationHeld = false;
        double requiredAAttenuationDb = 0.0;
        std::uint64_t calibrationGeneration = 0;
        int activeStimulus = 0;
        int pendingStimulus = 0;
        int answeredStimulus = 0;
        int revealedStimulusOneSide = -1;
        double aGainDb = 0.0;
        double bGainDb = 0.0;
        double aCueTruePeakDbtp = 0.0;
        double bCueTruePeakDbtp = 0.0;
        double pairedLoudnessDeltaDb = 0.0;
        double preservedPeakCeilingDbtp = -1.0;
        std::uint64_t pairedBlockCount = 0;
        std::int64_t aStartSample = 0;
        std::int64_t aEndSample = 0;
        std::int64_t bStartSample = 0;
        std::int64_t bEndSample = 0;
        std::int64_t aSampleRateHz = 0;
        std::int64_t bSampleRateHz = 0;
        int channels = 0;
        juce::String dawRevisionId;
        juce::String aCuePcmSha256;
        juce::String bCuePcmSha256;
        std::uint64_t stimulusOneAudibleFrames = 0;
        std::uint64_t stimulusTwoAudibleFrames = 0;
        std::uint64_t stimulusOneConfirmedSwitches = 0;
        std::uint64_t stimulusTwoConfirmedSwitches = 0;
        std::uint64_t firstCallbackSequence = 0;
        std::uint64_t lastCallbackSequence = 0;
        std::uint64_t sessionSequence = 0;
        juce::String trialId;
        juce::String assignmentCommitmentSha256;
        juce::String revealedNonceHex;
        juce::String rejectionCode;
    };

    class RuntimeV2Blind final
    {
    public:
        RuntimeV2Blind() = default;

        bool prepare (const std::shared_ptr<const RuntimeACaptureAudio>&,
                      const RuntimeCandidate&, const RuntimeCue&,
                      const std::shared_ptr<const RuntimeSource>&,
                      bool sampleRateConversionApproved);
        bool prepareWholeSong (const RuntimeACaptureAudio&, const RuntimeSource&,
                               const RuntimeContentAlignment&);
        void invalidate() noexcept;
        void clear() noexcept;

        bool start (bool approveLowerA = false) noexcept;
        bool startSession (bool approveLowerA, std::uint64_t auditionEpoch,
                           std::uint64_t outputGateToken, ReferenceBlindApproval expected = {}) noexcept;
        bool cancelUnheardStart() noexcept;
        bool cancelUnheardStart (ReferenceSessionRetirement&) noexcept;
        bool requestStimulus (int) noexcept;
        bool answer (int) noexcept;
        bool reveal() noexcept;
        void end() noexcept;
        bool completeNormalReturn() noexcept;
        bool completeNormalReturn (ReferenceSessionRetirement&) noexcept;
        void forceClearAfterAudioStopped() noexcept;
        void loseAudibleConfirmation() noexcept;
        bool render (juce::AudioBuffer<float>&, std::int64_t hostPosition,
                     bool positionValid, AudioPages* pages = nullptr,
                     std::int64_t mappedSourcePosition = -1) noexcept;
        bool renderInvalidatedA (juce::AudioBuffer<float>&,
                                 bool returnAllowed, bool holdAllowed = true) noexcept;
        void seedNormalSource (float blend, float gain) noexcept
        {
            pendingNormalGain.store (gain, std::memory_order_relaxed);
            pendingNormalBlend.store (blend, std::memory_order_release);
        }
        bool renderPausedA (juce::AudioBuffer<float>&) noexcept;
        using ReturnClock = std::chrono::steady_clock;
        void serviceStoppedReturn (bool playing, const std::atomic<std::uint64_t>& heartbeat,
                                   ReturnClock::time_point now = ReturnClock::now()) noexcept;
        std::uint64_t retirableOutputGateToken() const noexcept
        {
            const auto token = sessionOutputGateToken.load (std::memory_order_acquire);
            return lifecycle.load (std::memory_order_acquire) == normalConfirmed ? token : 0;
        }
        RuntimeV2BlindSnapshot snapshot() const;
        bool ongoing() const noexcept;
        // Blind がある（中止の後に END を待つものも含む）。無ければ endBlind は通常の試聴に触れない。
        bool engaged() const noexcept;
        bool listening() const noexcept;
        bool auditioning() const noexcept;
        ReferenceSessionIdentity activeSessionIdentity() const noexcept;
        bool matchesAuditionEpoch (std::uint64_t) const noexcept;
        bool renewAuditionEpoch (ReferenceSessionIdentity, std::uint64_t) noexcept;
        std::uint64_t activeOutputGateToken() const noexcept;
        bool holdingAttenuation() const noexcept;

    private:
        enum Lifecycle : int
        {
            unavailable = 0,
            preparing = 1,
            prepared = 2,
            approvalRequired = 3,
            armed = 4,
            active = 5,
            revealed = 6,
            invalidated = 7,
            returnRequested = 8,
            normalConfirmed = 9,
        };

        bool enterPreparation() noexcept;
        void publishSessionIdentity (std::uint64_t sequence,
                                     std::uint64_t auditionEpoch,
                                     std::uint64_t outputGateToken) noexcept;
        void clearSessionIdentity() noexcept;
        bool renderWholeSong (juce::AudioBuffer<float>&, AudioPages&, std::int64_t sourcePosition) noexcept;
        void restorePreparedGain() noexcept;
        void resetSession() noexcept;
        int sideForStimulus (int stimulus) const noexcept;
        static BlindPhase publicPhase (int lifecycle) noexcept;

        bool wholeSong = false;
        std::int64_t wholeSourceFrames = 0;
        double alignmentCorrelation = 0.0;
        std::int64_t alignmentSpreadSamples = 0;
        juce::AudioBuffer<float> liveScratch;
        std::atomic<float> pendingNormalBlend { -1.0f }, pendingNormalGain { 1.0f };
        float rtSourceBlend = 0.0f, rtSourceGainFrom = 1.0f;
        int rtSourceGainFrames = 0;
        std::vector<float> frozenA;
        std::vector<float> frozenB;
        std::int64_t aStartSample = 0;
        std::int64_t frameCount = 0;
        int channels = 0;
        int sampleRateHz = 0;
        bool loopEnabled = false;
        double aGainDb = 0.0;
        double bGainDb = 0.0;
        double requiredAAttenuationDb = 0.0;
        double aCueTruePeakDbtp = 0.0;
        double bCueTruePeakDbtp = 0.0;
        double pairedLoudnessDeltaDb = 0.0;
        double preservedPeakCeilingDbtp = -1.0;
        std::uint64_t pairedBlockCount = 0;
        std::int64_t bStartSample = 0;
        std::int64_t bEndSample = 0;
        int bSampleRateHz = 0;
        juce::String dawRevisionId;
        juce::String aCuePcmSha256;
        juce::String bCuePcmSha256;
        juce::String rejectionCode;
        juce::String trialId;
        juce::String assignmentCommitmentSha256;
        juce::String assignmentNonceHex;

        std::atomic<int> lifecycle { unavailable };
        std::uint64_t calibrationSerial = 0; // written in preparing, read by snapshot readers or START
        std::atomic<int> returnLifecycle { unavailable };
        // DeferredControl only, never read or reset by a render callback.
        ReturnClock::time_point lastReturnProgress {};
        std::uint64_t waitingSession = 0, waitingHeartbeat = 0;
        std::atomic<std::uint64_t> nextSessionSequence { 1 };
        std::atomic<std::uint64_t> sessionSequence { 0 };
        std::atomic<std::uint64_t> sessionAuditionEpoch { 0 };
        std::atomic<std::uint64_t> sessionOutputGateToken { 0 };
        std::atomic<int> callbacksInFlight { 0 };
        mutable std::atomic<int> snapshotReadersInFlight { 0 };
        std::atomic<bool> attenuationHoldActive { false };
        std::atomic<bool> normalReturnRequired { false };
        std::atomic<float> heldALinearGain { 1.0f };
        std::atomic<bool> stimulusOneIsB { false };
        // One atomic pairs the sequence (high bits) with the stimulus (low 2 bits).
        std::atomic<std::uint64_t> stimulusRequest { 0 };
        std::atomic<int> activeStimulus { 0 };
        std::atomic<int> answeredStimulus { 0 };
        std::atomic<std::uint64_t> confirmedSequence { 0 };
        std::atomic<std::uint64_t> callbackSequence { 0 };
        std::atomic<std::uint64_t> firstCallbackSequence { 0 };
        std::atomic<std::uint64_t> lastCallbackSequence { 0 };
        std::atomic<std::uint64_t> stimulusOneFrames { 0 };
        std::atomic<std::uint64_t> stimulusTwoFrames { 0 };
        std::atomic<std::uint64_t> stimulusOneSwitches { 0 };
        std::atomic<std::uint64_t> stimulusTwoSwitches { 0 };
    };
}
