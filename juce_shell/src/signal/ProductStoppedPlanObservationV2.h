#pragma once
#include "ProductAdmissionDiag.h"
#include "ProductStoppedPilotReceiveV2.h"
#include "ProductMeasuredStoppedPlanV2.h"
namespace
{
#if JUCE_WINDOWS
void observeStoppedPlanEntryV2 (hypha::signal_product::controller_plan::StoppedPilotHost host,
                                hypha::signal_product::Word now, bool localCadenceObserved, bool selectedPreObserved) noexcept
{
    using namespace hypha::signal_product;
    using namespace controller_plan;
    // No existing device-buffer or local-geometry field is a native V2 proof.
    // Until its independent producer is connected this route never creates a
    // V1 RunSpec, start grant or an audio command (including the initial pilot).
    const auto result = reviewMeasuredStoppedPilot (host, false, {}, now, nullptr, {});
    if (localCadenceObserved)
        admission_diag::observeLocalStoppedVst3Geometry();
    if (result.lane == StoppedPlanLane::waitForNative)
        admission_diag::observeStoppedContentPlan (selectedPreObserved ? "selected_pre_window_observed_waiting_for_native"
                                                                      : "waiting_for_native");
}
#endif
#if JUCE_MAC
void observeStoppedMacPlanEntryV2 (const char* family, hypha::signal_product::Word now,
                                   bool localCadenceObserved, bool selectedPreObserved) noexcept
{
    using namespace hypha::signal_product;
    using namespace controller_plan;
    const auto host = sameMacPilotFamily (family);
    // HAL-only data from a same-process output is not a monitored native route.
    // No product producer fills this object; both OS lanes continue waiting.
    const proposal::MacPilotInstalledRouteV2 unprovenNative {};
    if (localCadenceObserved)
        admission_diag::observeLocalStoppedVst3Geometry();
    const std::string_view familyName = family ? family : "";
    const bool measuredVst3 = familyName == "studio_vst3" || familyName == "cubase_vst3";
    // Identify only which VST3 family was asked for; none of its native route
    // fields, two-role ownership or a pilot receipt are supplied by this probe.
    auto measuredRoute = unprovenNative;
    measuredRoute.lane = familyName == "studio_vst3" ? proposal::MacPilotLaneV2::studioVst3
                                                     : proposal::MacPilotLaneV2::cubaseVst3;
    const auto result = measuredVst3
        ? reviewMeasuredStoppedPilot (host, false, {}, now, nullptr, {}, {}, &measuredRoute)
        : reviewReceivedStoppedPilot (host, false, {}, now, nullptr, {}, &unprovenNative);
    if (result.lane == StoppedPlanLane::waitForNative)
        admission_diag::observeStoppedContentPlan (selectedPreObserved ? "selected_pre_window_observed_waiting_for_native"
                                                                      : "waiting_for_native");
}
#endif
}
