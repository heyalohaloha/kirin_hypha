#pragma once

#include "LocalBlindEpochSnapshot.h"
#include "LocalBlindPreparation.h"
#include "LocalBlindSlot.h"
#include "PairCaptureBarrier.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>

namespace hypha::local_blind
{
enum class ProductSessionPhase : unsigned char
{
    idle,
    capturing,
    preparing,
    ready,
    armed,
    listening,
    revealed,
    returnPending,
    returned,
    failed
};

enum class ProductSessionFailure : unsigned char
{
    none,
    captureRequest,
    captureResult,
    preparation,
    publication,
    pairChanged
};

struct ProductSessionView
{
    ProductSessionPhase phase = ProductSessionPhase::idle;
    ProductSessionFailure failure = ProductSessionFailure::none;
    PreparationFailure preparationFailure = PreparationFailure::none;
    bool canRecapture = false;
    GainMatchPolicy gainPolicy = GainMatchPolicy::alignedActiveBlocksV1;
    TrialView trial;
    TrialReturnFacts returnFacts;
    std::uint32_t sampleRate = 0;
    int channels = 0;
    std::int64_t start = 0;
    std::int64_t frames = 0;
    double fixedPreGainDb = 0.0;
    double lowerPostGainDb = 0.0;
    std::uint64_t matchedAnalysisUnits = 0;
};

// Owns one admitted product trial from exact capture through an audio-confirmed return to A.
// Capture preparation and UI commands are serialized off RT. The Audio Thread only reads the
// immutable publication slot and epoch snapshot. The release callback is never called on RT.
class LocalBlindProductSession final
{
public:
    using ReleaseScope = std::function<bool (std::uint64_t)>;

    explicit LocalBlindProductSession (ReleaseScope releaseScopeIn)
        : releaseScope (std::move (releaseScopeIn)) {}

    bool beginCapture (std::uint64_t scopeEpoch, std::uint64_t captureGeneration,
                       GainMatchPolicy, TrialClockSignature = {}) noexcept;
    void failCaptureRequest() noexcept;
    bool acceptCapturedPair (const ExactCaptureRequest&, const ExactRangeCapture& post,
                             const ExactRangeCapture& pre,
                             const std::function<bool()>& secureAssignmentBit) noexcept;

    bool start (bool approveLowerPost = false) noexcept;
    bool startNamed (bool approveLowerPost = false) noexcept; // INV-LC17: PRE / POST by name
    bool startBlind() noexcept;                               // from the named A/B
    bool select (int stimulus) noexcept;
    bool answer (TrialAnswer) noexcept;
    bool reveal() noexcept;
    void stop() noexcept;
    TrialReturnFacts requestNormalReturn() noexcept;
    void invalidate() noexcept;
    void validatePair (const ExactPairBinding*) noexcept;

    ProductSessionView view() const noexcept;
    bool needsService() const noexcept;
    bool ownsOutputRealtime() noexcept
    {
        bool owned = false;
        if (output.withRealtimeTrial ([&] (const LocalBlindTrial& trial)
            { owned = trial.view().phase != TrialPhase::returned; }))
            return owned;
        const auto phase = basePhase.load (std::memory_order_acquire);
        return phase != ProductSessionPhase::idle && phase != ProductSessionPhase::returned
            && phase != ProductSessionPhase::failed;
    }
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL)
    template <typename F> void withAppTrialControlLock (F&& f)
    { const std::lock_guard<std::mutex> lock (controlLock); f(); }
   #endif
    void service() noexcept;

    bool hasPublishedRealtime() const noexcept { return output.hasPublishedRealtime(); }
    bool render (float* const* data, int outputChannels, int frames, TrialBlock block) noexcept
    {
        block.epochs = epochs.read();
        return output.render (data, outputChannels, frames, block);
    }

private:
    ProductSessionView viewUnderLock() const noexcept;
    void markFailed (ProductSessionFailure) noexcept;
    static ProductSessionPhase trialPhase (TrialPhase) noexcept;

    ReleaseScope releaseScope;
    mutable std::mutex controlLock;
    LocalBlindSlot output;
    LocalBlindEpochSnapshot epochs;
    static_assert (std::atomic<ProductSessionPhase>::is_always_lock_free);
    std::atomic<ProductSessionPhase> basePhase { ProductSessionPhase::idle };
    ProductSessionFailure failure = ProductSessionFailure::none;
    PreparationFailure preparationFailure = PreparationFailure::none;
    std::uint64_t scopeEpoch = 0;
    std::uint64_t expectedCaptureGeneration = 0;
    GainMatchPolicy gainPolicy = GainMatchPolicy::alignedActiveBlocksV1;
    TrialClockSignature admittedClock;
    ExactPairBinding capturedPair;
    bool releasePending = false;
    TrialReturnFacts retiredReturnFacts; // Until the next admission; never serialized.
    std::uint32_t sampleRate = 0;
    int channels = 0;
    std::int64_t startSample = 0;
    std::int64_t frameCount = 0;
    double fixedPreGainDb = 0.0;
    double lowerPostGainDb = 0.0;
    std::uint64_t matchedAnalysisUnits = 0;
};
}
