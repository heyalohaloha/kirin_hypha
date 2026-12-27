#pragma once
#include "ProductPilotOriginV2.h"

namespace hypha::signal_product::proposal
{
// This is a proposed placement for the receipt only. Wrapper normalisation
// is supplied by the existing native classification; this does not qualify
// bundles, grant admission, or override Logic's v1 route.
enum class MacPilotLaneV2 : std::uint8_t { unknown, logicAu, cubaseVst3, studioAu, studioVst3, reaperAu, proToolsAax };
struct MacPilotInstalledRouteV2
{
    MacPilotLaneV2 lane {};
    std::uint8_t wrapper {};
    bool sameProcess {}, nativeLoadObserved {}, nativeMonitoredRoute {},
         nativeTransportStopped {}, noHelper {};
};

inline bool mayConfirmMacPilotOriginV2 (const MacPilotInstalledRouteV2& path) noexcept
{
    if (! path.sameProcess || ! path.nativeLoadObserved || ! path.nativeMonitoredRoute
        || ! path.nativeTransportStopped || ! path.noHelper) return false;
    switch (path.lane)
    {
        case MacPilotLaneV2::cubaseVst3:
        case MacPilotLaneV2::studioVst3: return path.wrapper == 2;
        case MacPilotLaneV2::studioAu:
        case MacPilotLaneV2::reaperAu: return path.wrapper == 1;
        case MacPilotLaneV2::proToolsAax: return path.wrapper == 3;
        case MacPilotLaneV2::unknown:
        case MacPilotLaneV2::logicAu: return false;
    }
    return false;
}

template <typename Sample>
inline ContentOriginResultV2 confirmMacPilotOriginV2 (const MacPilotInstalledRouteV2& path,
    const AuthorizedCaptureV2& preWrite, const IndependentPilotMatchesV2& match, const float* exactPre,
    std::size_t exactFrames, const Sample* post, std::size_t postFrames) noexcept
{
    if (! mayConfirmMacPilotOriginV2 (path)) return {};
    const auto candidate = contentOrigin (preWrite,match);
    if (! candidate.accepted
        || ! verifyRawPilotApertures (preWrite,exactPre,exactFrames,post,postFrames,candidate.postFirstFrame))
        return {};
    return candidate;
}
}
