#pragma once
#include "ProductStoppedMacPlanEntryV2.h"

namespace hypha::signal_product::controller_plan
{
// May only be produced by the existing bounded, non-audio correlation worker
// from its current retained PCM. A local clock/nominal buffer is not a window.
struct StoppedPilotSearchV2
{
    proposal::PilotBindingV2 binding {};
    std::uint64_t captureId {}, earliest {}, latest {}, left {}, right {};
    bool leftUnique {}, rightUnique {};
};
struct StoppedPilotCaptureViewV2
{
    const proposal::AuthorizedCaptureV2* ownerCapture {};
    const proposal::PilotCaptureBlockV2* spans {};
    std::size_t spanCount {};
    std::uint64_t retainedCaptureId {};
    StoppedPilotPcmView samples {};
    const StoppedPilotSearchV2* currentSearch {};
};

inline std::optional<proposal::IndependentPilotMatchesV2> receiveStoppedPilot (
    const proposal::PilotBindingV2& current, const StoppedPilotCaptureViewV2& data) noexcept
{
    const auto* capture = data.ownerCapture;
    const auto* search = data.currentSearch;
    if (! capture || ! search || ! current.complete() || ! capture->binding.same (current)
        || ! search->binding.same (current) || ! data.retainedCaptureId || search->captureId != data.retainedCaptureId
        || ! data.spans || ! data.spanCount || data.spanCount > 2048 || capture->interrupted
        || ! capture->existingDownstreamMute || ! capture->actualPreWrite
        || ! search->leftUnique || (capture->channels == 2 && ! search->rightUnique)
        || capture->captureStart >= capture->captureEnd || search->earliest > search->latest
        || search->earliest < capture->captureStart || search->latest >= capture->captureEnd
        || search->left < search->earliest || search->left > search->latest
        || (capture->channels == 2 && (search->right < search->earliest || search->right > search->latest)))
        return {};
    proposal::PilotCaptureContinuityV2 continuity (*capture);
    for (std::size_t i = 0; i < data.spanCount; ++i)
        if (! continuity.accept (data.spans[i])) return {};
    if (! continuity.complete()) return {};
    const auto& p = data.samples;
    // The accepted bin is not assumed to prove the earlier/later apertures.
    // Retain the original common integer origin and verify raw PCM separately
    // on both lanes before creating the local receipt.
    if (! proposal::verifyRawPilotApertures (*capture,p.exactPre,p.exactFrames,p.post,p.postFrames,search->left))
        return {};
    const proposal::IndependentPilotMatchesV2 matches {
        current,search->left,search->left,search->left,search->right,
        static_cast<std::uint32_t> (p.exactFrames),true,true,true,capture->channels == 2
    };
    return proposal::contentOrigin (*capture,matches).accepted ? std::optional{matches} : std::nullopt;
}

inline StoppedPlanDecision reviewReceivedStoppedPilot (StoppedPilotHost host, bool configuredV1,
    const proposal::PilotBindingV2& current, std::uint64_t now, const StoppedNativeProof* native,
    const StoppedPilotCaptureViewV2& data = {}, const proposal::MacPilotInstalledRouteV2* path = nullptr) noexcept
{
    using Host = StoppedPilotHost;
    using Lane = StoppedPlanLane;
    if (configuredV1) return {Lane::configuredV1,{}};
    if (! candidateStoppedPilot (host)) return {Lane::ineligible,{}};
    const bool mac = host == Host::cubaseMac || host == Host::studioMac || host == Host::reaperAuMac || host == Host::aaxMac;
    if (mac != (path != nullptr)) return {Lane::waitForNative,{}};
    const auto choose = [&] (const proposal::IndependentPilotMatchesV2* match) {
        if (path) return chooseStoppedMacPlan (host,false,*path,current,now,native,data.ownerCapture,match,data.samples);
        return chooseStoppedPlan (host,false,current,now,native,data.ownerCapture,match,data.samples);
    };
    const auto waiting = choose (nullptr);
    if (waiting.lane != StoppedPlanLane::waitForPilot) return waiting;
    const auto receipt = receiveStoppedPilot (current,data);
    return receipt ? choose (&*receipt) : waiting;
}
}
