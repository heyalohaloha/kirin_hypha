#pragma once
#include "ProductMeasuredStoppedPairInputV2.h"

namespace hypha::signal_product::controller_plan
{
// PRE measurement observation only: no PCM, command, quiet, clock-domain
// assertion, or qualification can be created by delivery through this slot.
using StoppedCadenceWireV2 = std::array<std::uint8_t,320>;
struct ExpectedCadenceDeliveryV2
{
    MeasuredStoppedExpectedV2 trial {};
    std::uint64_t prePrepare {};
    std::uint32_t process {}, rate {};
    std::uint8_t channels {}, precision {};
};

// Explicit LE: never serialise C++ struct layout or padding.
inline StoppedCadenceWireV2 packStoppedPreCadence (const MeasuredStoppedDeliveryV2& x) noexcept
{
    StoppedCadenceWireV2 out{0x48,0x53,0x43,2};
    std::size_t i=4;
    const auto put=[&](std::uint64_t v, unsigned n){ for(unsigned b=0;b<n;++b) out[i++]=static_cast<std::uint8_t>(v>>(8*b)); };
    for (auto v:{x.binding.run,x.binding.press,x.binding.route,x.binding.epoch,x.binding.program,
                 x.endpoint,x.prepare,x.epoch,x.clockDomain,x.stoppedPosition}) put(v,8);
    put(x.rate,4); put(x.process,4); put(x.channels,1); put(x.precision,1); put(x.wrapper,1); put(x.post?1u:0u,1);
    for (const auto& p:x.window) { put(p.first,8); put(p.hostNs,8); put(p.arrivedNs,8); put(p.frames,4); }
    return out;
}

// On the control/IO handoff: exact selected PRE is independently resolved by
// the caller. Never select it, invent its prepare/epoch, or adopt its clock
// from the payload. POST rechecks its own current revision after read.
inline std::optional<MeasuredStoppedDeliveryV2> readStoppedPreCadence (
    const std::uint8_t* raw, std::size_t length, const ExpectedCadenceDeliveryV2& e,
    std::uint64_t now) noexcept
{
    constexpr std::uint64_t maxAge=100000000;
    if (!raw || length!=StoppedCadenceWireV2{}.size() || raw[0]!=0x48 || raw[1]!=0x53 || raw[2]!=0x43 || raw[3]!=2)
        return {};
    const auto& t=e.trial;
    if (!t.binding.complete() || !t.orderedPre || !t.orderedPost || t.orderedPre==t.orderedPost
        || !t.preEpoch || !t.postEpoch || !t.clockDomain || !t.pressedAt || now<t.pressedAt || !e.prePrepare
        || !e.process || e.rate<8000 || e.rate>384000
        || (e.channels!=1 && e.channels!=2) || (e.precision!=32 && e.precision!=64)) return {};
    std::size_t i=4;
    const auto get=[&](unsigned n){ std::uint64_t v=0; for(unsigned b=0;b<n;++b) v|=std::uint64_t(raw[i++])<<(8*b); return v; };
    MeasuredStoppedDeliveryV2 x{};
    x.binding={get(8),get(8),get(8),get(8),get(8)};
    x.endpoint=get(8); x.prepare=get(8); x.epoch=get(8); x.clockDomain=get(8); x.stoppedPosition=get(8);
    x.rate=static_cast<std::uint32_t>(get(4)); x.process=static_cast<std::uint32_t>(get(4));
    x.channels=static_cast<std::uint8_t>(get(1)); x.precision=static_cast<std::uint8_t>(get(1));
    x.wrapper=static_cast<std::uint8_t>(get(1));
    if (get(1)!=0 || !x.binding.same(t.binding) || x.endpoint!=t.orderedPre || x.prepare!=e.prePrepare
        || x.epoch!=t.preEpoch || x.clockDomain!=t.clockDomain || x.process!=e.process || x.rate!=e.rate
        || x.channels!=e.channels || x.precision!=e.precision || x.wrapper!=2) return {};
    for (std::size_t k=0;k<x.window.size();++k)
    {
        auto& b=x.window[k]; b={get(8),get(8),get(8),static_cast<std::uint32_t>(get(4))};
        if (!b.hostNs || b.arrivedNs<t.pressedAt || b.arrivedNs>now || !b.frames || b.frames>4096
           || b.first>std::numeric_limits<std::uint64_t>::max()-b.frames) return {};
        if (k)
        {
            const auto& p=x.window[k-1];
            if (b.hostNs<=p.hostNs || b.arrivedNs<=p.arrivedNs || p.frames!=b.frames || p.first+p.frames!=b.first)
                return {};
        }
    }
    if (now-x.window.back().arrivedNs>=maxAge) return {};
    return x;
}

// Bridge is deliberately still read-only. Call only after the IO worker hands
// back the selected PRE's bytes AND a fresh local POST control snapshot.
inline StoppedPlanDecision reviewExchangedStoppedCadence (
    StoppedPilotHost host, const ExpectedCadenceDeliveryV2& wanted,
    const std::uint8_t* raw, std::size_t size, std::uint64_t now,
    const MeasuredStoppedDeliveryV2* observedPost, const StoppedNativeProof* native,
    const proposal::MacPilotInstalledRouteV2* mac = nullptr) noexcept
{
    const auto pre=readStoppedPreCadence(raw,size,wanted,now);
    return reviewDeliveredMeasuredStoppedPair(host,wanted.trial,now,pre?&*pre:nullptr,observedPost,native,{},mac);
}
}
