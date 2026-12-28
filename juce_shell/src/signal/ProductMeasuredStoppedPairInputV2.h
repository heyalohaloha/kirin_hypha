#pragma once
#include "MeasuredStoppedCadenceProducerV2.h"
#include "ProductMeasuredStoppedPlanV2.h"

namespace hypha::signal_product::controller_plan
{
// Control-side DTO. Copy the raw window from the passive observer, never from
// the DAW's I/O settings or an on-screen pairing. No lease, PCM or command.
struct MeasuredStoppedDeliveryV2
{
    proposal::PilotBindingV2 binding {};
    std::uint64_t endpoint {}, prepare {}, epoch {}, clockDomain {}, stoppedPosition {};
    std::uint32_t rate {}, process {};
    std::uint8_t channels {}, precision {}, wrapper {};
    bool post {};
    MeasuredStoppedCadenceProducerV2::Window window {};
};
struct MeasuredStoppedExpectedV2
{
    proposal::PilotBindingV2 binding {};
    std::uint64_t orderedPre {}, orderedPost {}, preEpoch {}, postEpoch {}, clockDomain {};
    std::uint64_t pressedAt {}, retainedCaptureId {};
    std::uint64_t independentObserver {}; // resolved by the current native route owner; not the reported observer
};

// Input must come from the exact existing ordered native route owner; merely
// seeing two plug-in editors, two local clocks or HAL cannot supply expected.
// A future bridge can transfer this fixed-width value without changing V1.
inline StoppedPlanDecision reviewDeliveredMeasuredStoppedPair (StoppedPilotHost host,
    const MeasuredStoppedExpectedV2& expected, std::uint64_t now,
    const MeasuredStoppedDeliveryV2* pre, const MeasuredStoppedDeliveryV2* post,
    const StoppedNativeProof* witness, const StoppedPilotCaptureViewV2& capture = {},
    const proposal::MacPilotInstalledRouteV2* mac = nullptr) noexcept
{
    using L = StoppedPlanLane;
    if (! measuredStoppedHost (host, mac)) return {L::ineligible, {}};
    if (! pre || ! post || ! witness || ! expected.pressedAt) return {L::waitForNative, {}};
    MeasuredStoppedSideV2 a{}, z{};
    const auto unpack = [&] (const MeasuredStoppedDeliveryV2& from, MeasuredStoppedSideV2& to) {
        to = {from.binding, from.endpoint, from.prepare, from.epoch, from.clockDomain, from.stoppedPosition,
              from.window.back().arrivedNs, from.rate, from.process, from.channels, from.precision,
              from.wrapper, from.window.size(), from.post, {}};
        for (std::size_t i = 0; i < from.window.size(); ++i)
        {
            const auto& row = from.window[i];
            if (row.arrivedNs < expected.pressedAt || row.arrivedNs > now
                || (i && from.window[i-1].arrivedNs >= row.arrivedNs))
                return false;
            // Every record in the passive export has these facts, or the
            // writer dropped the entire interrupted window instead.
            to.blocks[i] = {row.first, row.hostNs, row.frames, true, true, true, true};
        }
        return true;
    };
    if (! unpack (*pre,a) || ! unpack (*post,z)) return {L::waitForNative,{}};
    const MeasuredStoppedPairV2 pair {&a,&z,expected.orderedPre,expected.orderedPost,expected.clockDomain,
        expected.preEpoch,expected.postEpoch,expected.retainedCaptureId,expected.pressedAt};
    return reviewMeasuredStoppedPilot (host,false,expected.binding,now,witness,pair,capture,mac);
}
}
