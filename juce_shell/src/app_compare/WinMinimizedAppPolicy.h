#pragma once
#include <cstdint>
#include <cstddef>
namespace hypha::app_compare::win_minimized
{
// Only existing visible top-level windows, with a narrow iconic exception
// to size/cloak. An entirely hidden/non-iconic window is not a new listing.
constexpr bool visibleGeometry(bool visible,bool root,bool excluded,bool knownCloak,
                               bool cloaked,bool positiveRect,bool iconic) noexcept
{
    return visible && root && !excluded && knownCloak
        && (iconic || (!cloaked && positiveRect));
}
struct Candidate { std::uint32_t pid {}; std::uint64_t birth {}; bool exactId {}, allowed {}, activeSingle {}; };
constexpr Candidate choose(const Candidate* candidates,std::size_t count) noexcept
{
    Candidate only {}, active {}; unsigned n=0, a=0;
    for(std::size_t i=0;i<count;++i)
    {
        const auto c=candidates[i];
        if(c.pid<=1 || !c.birth || !c.exactId || !c.allowed) continue;
        // Duplicate process inventory rows are ambiguity, not extra evidence.
        for(std::size_t j=0;j<i;++j)
            if(candidates[j].pid==c.pid) return {};
        ++n;only=c;
        if(c.activeSingle){++a;active=c;}
    }
    if(n==1) return only;
    if(n>1 && a==1) return active;
    return {};
}
}
