#pragma once
#include <cstdint>
#include <optional>
namespace hypha::app_compare::win_tree
{
// Read-only proof for ranking and existing direct-volume admission. Never changes
// the capture TargetProcessId or grants another process, common ancestor or broker.
template<class Identity, class Links, class ReadBirth>
std::optional<Identity> provenParent(Identity child, const Links& links, ReadBirth readBirth,
                                     std::uint32_t host, std::uint32_t shell = 0) noexcept
{
    if (child.pid<=1 || child.pid==host || child.pid==shell || !child.birth
        || readBirth(child.pid)!=child.birth) return {};
    std::uint32_t parent=0; unsigned matches=0;
    for(const auto& l:links)
        if(l.pid==child.pid){parent=l.parent;++matches;}
    if(matches!=1 || parent<=1 || parent==child.pid || parent==host || parent==shell) return {};
    const auto birth=readBirth(parent);
    if(!birth || birth>=child.birth) return {};
    // Recheck the child after querying the parent; a recycled PID is not proof.
    if(readBirth(child.pid)!=child.birth) return {};
    return Identity{parent,birth};
}
template<class Identity,class Links,class ReadBirth>
bool belongs(Identity root,Identity leaf,const Links& links,ReadBirth readBirth,std::uint32_t host) noexcept
{
    if(root.pid<=1 || root.pid==host || !root.birth || readBirth(root.pid)!=root.birth) return false;
    for(unsigned i=0;i<64;++i)
    {
        if(leaf.pid<=1 || leaf.pid==host || !leaf.birth || readBirth(leaf.pid)!=leaf.birth) return false;
        if(leaf.pid==root.pid) return leaf.birth==root.birth && readBirth(root.pid)==root.birth;
        const auto parent=provenParent(leaf,links,readBirth,host);
        if(!parent || parent->birth<root.birth) return false;
        leaf=*parent;
    }
    return false;
}
}
