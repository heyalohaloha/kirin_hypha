#pragma once
#include "ProductMeasuredStoppedPairInputV2.h"

namespace hypha::signal_product::controller_plan
{
enum class StoppedQuietResultV2 : std::uint8_t { unobserved, quiet, sounded, unknown };
struct IndependentStoppedPilotSpanV2
{
    proposal::PilotBindingV2 binding {};
    std::uint64_t observer {}, clockDomain {}, start {}, end {}, observedAt {};
    StoppedQuietResultV2 result {};
};
struct PostStoppedPilotFenceV2
{
    proposal::PilotBindingV2 binding {};
    std::uint64_t postEndpoint {}, prepare {}, clockDomain {}, captureId {}, start {}, end {}, observedAt {};
    bool clearedBeforeFirstWrite {}, uninterrupted {};
};

// Control-side join for the current owner's actual pre-write, captured POST
// and pinned third-party downstream evidence. Not called to approve any output;
// possession of PCM or a "pilot pending" receipt does not arm a lease.
inline StoppedPlanDecision reviewFencedStoppedPilot (StoppedPilotHost host,
    const MeasuredStoppedExpectedV2& expected, std::uint64_t now, const MeasuredStoppedDeliveryV2* pre,
    const MeasuredStoppedDeliveryV2* post, const StoppedNativeProof* witness,
    const IndependentStoppedPilotSpanV2* quiet, const PostStoppedPilotFenceV2* fence,
    const StoppedPilotCaptureViewV2& data, const proposal::MacPilotInstalledRouteV2* mac = nullptr) noexcept
{
    using L=StoppedPlanLane;
    const auto waiting=reviewDeliveredMeasuredStoppedPair(host,expected,now,pre,post,witness,{},mac);
    if (waiting.lane!=L::waitForPilot) return waiting;
    const auto* receipt=data.ownerCapture;
    if (! witness || !receipt || !quiet || !fence
        || !expected.retainedCaptureId || data.retainedCaptureId!=expected.retainedCaptureId
        || !quiet->binding.same(expected.binding) || !fence->binding.same(expected.binding)
        || !receipt->binding.same(expected.binding)
        || ! expected.independentObserver || quiet->observer != expected.independentObserver
        || quiet->observer==expected.orderedPre || quiet->observer==expected.orderedPost
        || quiet->result!=StoppedQuietResultV2::quiet || !expected.clockDomain
        || quiet->clockDomain!=expected.clockDomain || fence->clockDomain!=expected.clockDomain
        || quiet->observedAt<data.samples.observedAt || fence->observedAt<data.samples.observedAt
        || quiet->observedAt>now || fence->observedAt>now
        || quiet->observedAt>=witness->expiresAt || fence->observedAt>=witness->expiresAt
        || quiet->start>receipt->captureStart || quiet->end<receipt->captureEnd
        || fence->postEndpoint!=expected.orderedPost || fence->prepare!=witness->postPrepare
        || fence->captureId!=data.retainedCaptureId || fence->start>receipt->captureStart || fence->end<receipt->captureEnd
        || !fence->clearedBeforeFirstWrite || !fence->uninterrupted)
        return waiting;
    return reviewDeliveredMeasuredStoppedPair(host,expected,now,pre,post,witness,data,mac);
}
}
