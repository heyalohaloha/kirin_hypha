#pragma once
#include "MeasuredStoppedCadenceProducerV2.h"
#include <algorithm>
#include <array>
#include <limits>
#include <type_traits>
#include <cstring>
#include <optional>

namespace hypha::signal_product
{
using CadenceWordV2=std::uint64_t;
struct CadenceAddressV2 { char project[65]{}, instance[65]{}; };
struct CadenceDiscoveryV2
{
    CadenceAddressV2 address, selected;
    CadenceWordV2 prepare {}, epoch {}, position {};
    std::uint32_t pid {}, rate {};
    std::uint8_t channels {}, precision {}, post {};
    char identity[128]{};
    MeasuredStoppedCadenceProducerV2::Window blocks {};
};
static_assert (std::is_standard_layout_v<CadenceDiscoveryV2> && std::is_trivially_copyable_v<CadenceDiscoveryV2>);
enum CadenceOpV2 : unsigned { cadencePublish = 1, cadenceRead = 2, cadenceForget = 3 };
using StoppedCadenceExchangeV2 = CadenceWordV2 (*) (unsigned, CadenceWordV2, const CadenceDiscoveryV2*,
    CadenceDiscoveryV2*, CadenceWordV2, std::size_t) noexcept;

// Message-thread snapshot lane only, in the exact loaded POST registry.
// Endpoint instance and passive clocks identify data, never ownership,
// order, output, independent native clock domain, or current press.
class StoppedCadenceRegistryV2
{
    struct Entry {CadenceWordV2 token {}; CadenceDiscoveryV2 value {};};
    std::array<Entry,16> rows{};
    CadenceWordV2 next {};
    static bool named (const CadenceAddressV2& a) noexcept { return *a.project && *a.instance; }
    static bool equal (const CadenceAddressV2& a, const CadenceAddressV2& b) noexcept
    { return std::strncmp(a.project,b.project,65)==0 && std::strncmp(a.instance,b.instance,65)==0; }
    static bool fresh (const CadenceDiscoveryV2& x,CadenceWordV2 now) noexcept
    {
        const auto latest=x.blocks.back().arrivedNs;
        if (!latest || now<latest || now-latest>=100000000) return false;
        // A fresh suffix cannot repair a missing or contradictory earlier block.
        for (std::size_t i=0;i<x.blocks.size();++i)
        {
            const auto& b=x.blocks[i];
            if (!b.hostNs || !b.arrivedNs || b.arrivedNs>now || !b.frames || b.frames>4096
                || b.first>(std::numeric_limits<CadenceWordV2>::max)()-b.frames) return false;
            if (i)
            {
                const auto& a=x.blocks[i-1];
                if (a.hostNs>=b.hostNs || a.arrivedNs>=b.arrivedNs || a.frames!=b.frames
                    || a.first+a.frames!=b.first) return false;
            }
        }
        return true;
    }
public:
    CadenceWordV2 publish(CadenceWordV2 token,const CadenceDiscoveryV2& x,CadenceWordV2 now) noexcept
    {
        if (x.post || !named(x.address) || !x.prepare || !x.epoch || !x.pid || !x.rate || !*x.identity
            || (x.channels!=1 && x.channels!=2) || (x.precision!=32 && x.precision!=64) || !fresh(x,now)) return 0;
        for (auto& r:rows)
            if (token && token==r.token)
            {
                if (r.value.pid!=x.pid || !equal(r.value.address,x.address)) { r={}; break; }
                if (x.blocks.back().arrivedNs<r.value.blocks.back().arrivedNs) return 0;
                r.value=x; return token;
            }
        for (auto& r:rows)
            if (!r.token || !fresh(r.value,now))
            {
                if (next==(std::numeric_limits<CadenceWordV2>::max)()) return 0;
                next=(std::max)(next+1,now);
                r={next,x}; return r.token;
            }
        return 0;
    }
    void forget(CadenceWordV2 token) noexcept
    { for (auto& r:rows) if (token && r.token==token) { r={}; return; } }
    std::optional<CadenceDiscoveryV2> find(const CadenceDiscoveryV2& post,CadenceWordV2 now) const noexcept
    {
        if (post.post!=1 || !named(post.address) || !named(post.selected) || !post.pid || !post.prepare || !post.epoch
            || equal(post.address,post.selected) || !fresh(post,now)) return {};
        const CadenceDiscoveryV2* found=nullptr;
        for (const auto& r:rows)
        {
            const auto& pre=r.value;
            if (!r.token || !fresh(pre,now) || !equal(pre.address,post.selected) || pre.pid!=post.pid) continue;
            if (found) return {}; // no duplicate PRE, even if the other copy has a different format
            found=&pre;
        }
        if (!found || std::strncmp(found->identity,post.identity,128)!=0 || found->position!=post.position
            || found->rate!=post.rate || found->channels!=post.channels || found->precision!=post.precision) return {};
        return *found;
    }
};
}
#if ! KIRIN_HYPHA_PRE_DISPLAY && defined(HYPHA_SIGNAL_EXPORT)
extern "C" HYPHA_SIGNAL_EXPORT hypha::signal_product::CadenceWordV2 kirin_hypha_product_stopped_observe_v2(
    unsigned op, hypha::signal_product::CadenceWordV2 token, const hypha::signal_product::CadenceDiscoveryV2* in,
    hypha::signal_product::CadenceDiscoveryV2* out, hypha::signal_product::CadenceWordV2 now, std::size_t size) noexcept;
#endif
