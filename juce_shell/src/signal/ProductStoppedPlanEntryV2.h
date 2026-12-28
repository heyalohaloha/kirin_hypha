#pragma once
#include "ProductPilotOriginV2.h"
#include <optional>

namespace hypha::signal_product::controller_plan
{
enum class StoppedPlanLane : std::uint8_t { configuredV1, waitForNative, waitForPilot, contentPlanV2, ineligible };
enum class StoppedPilotHost : std::uint8_t { unknown, studioWin, sonarWin, cubaseWin, cubaseMac, studioMac, reaperAuMac, aaxMac, logic };
struct StoppedNativeProof
{
    proposal::PilotBindingV2 binding {};
    std::uint64_t observedAt {}, expiresAt {}, prePrepare {}, postPrepare {};
    std::uint32_t rate {};
    bool knownStopped {}, orderedNativePair {}, independentlyQuiet {}, completelyLoaded {};
};
struct ContentPlanV2
{
    proposal::PilotBindingV2 binding {};
    std::uint64_t receivedOrigin {};
    std::uint32_t rate {};
};
struct StoppedPilotPcmView
{
    const float* exactPre {};
    std::size_t exactFrames {};
    const float* post {};
    std::size_t postFrames {};
    std::uint64_t observedAt {}, prePrepare {}, postPrepare {};
};
struct StoppedPlanDecision
{
    StoppedPlanLane lane;
    std::optional<ContentPlanV2> content;
};

constexpr bool sameConfiguredPlan (std::uint32_t offered, std::uint32_t device) noexcept
{
    // V1 route unchanged. Its actual validity is proven by readHostBuffer and
    // the registry. Zero is not accepted by selecting the V2 content route.
    return offered == device;
}

inline bool candidateStoppedPilot (StoppedPilotHost host) noexcept
{
    return host != StoppedPilotHost::unknown && host != StoppedPilotHost::logic;
}

// Called on the control thread, after independent native evidence. This is
// not a command and carries no waveform, gate lease, or disposition to write
// samples. A pilot receipt can select the plan only after its existing gate.
inline StoppedPlanDecision chooseStoppedPlan (StoppedPilotHost host, bool configuredV1,
    const proposal::PilotBindingV2& currentRequest, std::uint64_t now,
    const StoppedNativeProof* native, const proposal::AuthorizedCaptureV2* capture,
    const proposal::IndependentPilotMatchesV2* content, StoppedPilotPcmView pcm = {}) noexcept
{
    using Lane = StoppedPlanLane;
    if (configuredV1) return {Lane::configuredV1,{}};
    if (! candidateStoppedPilot (host)) return {Lane::ineligible,{}};
    if (! native || ! currentRequest.complete() || ! native->binding.same (currentRequest)
        || ! native->observedAt || now < native->observedAt || now >= native->expiresAt
        || ! native->prePrepare || ! native->postPrepare || native->rate < 8000 || native->rate > 384000
        || ! native->knownStopped || ! native->orderedNativePair || ! native->independentlyQuiet || ! native->completelyLoaded)
        return {Lane::waitForNative,{}};
    if (! capture || ! content || ! capture->binding.same (currentRequest) || capture->rate != native->rate
        || pcm.observedAt < native->observedAt || pcm.observedAt > now || pcm.observedAt >= native->expiresAt
        || pcm.prePrepare != native->prePrepare || pcm.postPrepare != native->postPrepare)
        return {Lane::waitForPilot,{}};
    if (const auto origin = proposal::contentOrigin (*capture,*content);
        origin.accepted && proposal::verifyRawPilotApertures (
            *capture,pcm.exactPre,pcm.exactFrames,pcm.post,pcm.postFrames,origin.postFirstFrame))
        return {Lane::contentPlanV2,ContentPlanV2{currentRequest,origin.postFirstFrame,native->rate}};
    return {Lane::waitForPilot,{}};
}
}
