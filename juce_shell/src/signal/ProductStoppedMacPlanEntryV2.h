#pragma once
#include "ProductStoppedPlanEntryV2.h"
#include "ProductPilotMacPlanV2.h"
#include <string_view>

namespace hypha::signal_product::controller_plan
{
// Reader for the supported Mac adapter labels already obtained from the
// complete executable/wrapper. This label does not prove ownership or safety.
inline StoppedPilotHost sameMacPilotFamily (std::string_view nativeFamily) noexcept
{
    if (nativeFamily == "cubase_vst3") return StoppedPilotHost::cubaseMac;
    if (nativeFamily == "studio_au" || nativeFamily == "studio_vst3") return StoppedPilotHost::studioMac;
    if (nativeFamily == "reaper_au") return StoppedPilotHost::reaperAuMac;
    if (nativeFamily == "protools_aax") return StoppedPilotHost::aaxMac;
    return StoppedPilotHost::unknown;
}

inline StoppedPlanDecision chooseStoppedMacPlan (StoppedPilotHost host,
    bool configuredV1, const proposal::MacPilotInstalledRouteV2& macRoute,
    const proposal::PilotBindingV2& currentRequest, std::uint64_t now,
    const StoppedNativeProof* native, const proposal::AuthorizedCaptureV2* capture,
    const proposal::IndependentPilotMatchesV2* match, StoppedPilotPcmView pcm = {}) noexcept
{
    using Mac = proposal::MacPilotLaneV2;
    using Host = StoppedPilotHost;
    using Lane = StoppedPlanLane;
    if (configuredV1) return {Lane::configuredV1,{}};
    if (host == Host::logic || host == Host::unknown) return {Lane::ineligible,{}};
    const bool scoped = (host == Host::cubaseMac && macRoute.lane == Mac::cubaseVst3)
        || (host == Host::studioMac && (macRoute.lane == Mac::studioAu || macRoute.lane == Mac::studioVst3))
        || (host == Host::reaperAuMac && macRoute.lane == Mac::reaperAu)
        || (host == Host::aaxMac && macRoute.lane == Mac::proToolsAax);
    if (! scoped || ! proposal::mayConfirmMacPilotOriginV2 (macRoute))
        return {Lane::waitForNative,{}};
    const auto current = chooseStoppedPlan (host,false,currentRequest,now,native,capture,match,pcm);
    if (current.lane != Lane::contentPlanV2 || ! capture || ! match) return current;
    // Preserve the product-specific Mac native-route condition and check the
    // actual original PCM through the exact adapter before publishing a draft.
    const auto macContent = proposal::confirmMacPilotOriginV2 (
        macRoute,*capture,*match,pcm.exactPre,pcm.exactFrames,pcm.post,pcm.postFrames);
    return macContent.accepted ? current : StoppedPlanDecision{Lane::waitForPilot,{}};
}
}
