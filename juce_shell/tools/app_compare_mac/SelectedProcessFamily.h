#pragma once
#include "SelectedProcessTap.h"
#include <cstdint>
#include <algorithm>
#include <functional>
#include <vector>
namespace hypha::app_compare::mac
{
// A control-thread snapshot supplied by the native adapter only after checking
// the same-user process identity. An attributed responsibility is not a new
// picker grant. Unavailable/shared/ambiguous ownership must be represented as
// unknown ({}), not a guessed bundle or PID.
struct FamilyNode
{
    ProcessIdentity identity{};
    ProcessIdentity responsible{};
    bool sameUser = false;
    bool independentApplication = false;
    bool excluded = false;
    bool uniqueResponsibility = false;
};
constexpr bool sameBirth(ProcessIdentity a, ProcessIdentity b) noexcept
{
    return a.pid > 1 && a.birthSeconds > 0 && a.birthMicroseconds < 1000000
        && a.pid == b.pid && a.birthSeconds == b.birthSeconds
        && a.birthMicroseconds == b.birthMicroseconds;
}
constexpr bool validFamilyIdentity(ProcessIdentity value) noexcept
{
    return value.pid > 1 && value.parentPid > 0 && value.birthSeconds > 0
        && value.birthMicroseconds < 1000000;
}
constexpr bool olderOrSame(ProcessIdentity ancestor, ProcessIdentity child) noexcept
{
    return validFamilyIdentity(ancestor) && validFamilyIdentity(child)
        && (ancestor.birthSeconds < child.birthSeconds
            || (ancestor.birthSeconds == child.birthSeconds
                && ancestor.birthMicroseconds <= child.birthMicroseconds));
}
inline const FamilyNode* uniqueNode(const std::vector<FamilyNode>& nodes, int pid) noexcept
{
    const FamilyNode* found = nullptr;
    for (const auto& n : nodes)
        if (n.identity.pid == pid)
        {
            if (found) return nullptr;
            found = &n;
        }
    return found;
}
inline bool allowedMember(const std::vector<FamilyNode>& nodes, ProcessIdentity selected,
                          int helper, int host, int candidate) noexcept
{
    if (selected.pid <= 1 || helper <= 1 || host <= 1 || selected.pid == helper
        || selected.pid == host || candidate <= 1 || candidate == helper || candidate == host)
        return false;
    const auto* root = uniqueNode(nodes, selected.pid);
    const auto* leaf = uniqueNode(nodes, candidate);
    if (!root || !leaf || !validFamilyIdentity(root->identity) || !validFamilyIdentity(leaf->identity)
        || !root->sameUser || root->excluded || !sameBirth(root->identity, selected)
        || root->identity.parentPid != selected.parentPid || !leaf->sameUser || leaf->excluded)
        return false;
    if (candidate == selected.pid) return true;
    if (leaf->independentApplication || !olderOrSame(selected,leaf->identity)
        || (leaf->responsible.pid > 1 && (!leaf->uniqueResponsibility || !sameBirth(leaf->responsible,selected))))
        return false;
    auto* node = leaf;
    bool detachedAtSystemParent = false;
    for (std::size_t hop = 0; hop < nodes.size(); ++hop)
    {
        if (node->identity.parentPid == 1u) { detachedAtSystemParent = true; break; }
        const auto* parent = uniqueNode(nodes, static_cast<int>(node->identity.parentPid));
        if (!parent || !parent->sameUser || parent->excluded ||
            !olderOrSame(parent->identity,node->identity) ||
            parent->identity.pid == helper || parent->identity.pid == host)
            return false;
        if (sameBirth(parent->identity,selected)) return true;
        if (parent->independentApplication || parent == node
            || (parent->responsible.pid > 1 && (!parent->uniqueResponsibility || !sameBirth(parent->responsible,selected))))
            return false;
        node = parent;
    }
    // A detached child may be eligible only with independently verified unique
    // attribution to the exact selected birth identity. No fallback by name,
    // path, process group, regular-app sibling, or unknown ancestor.
    return detachedAtSystemParent && leaf->uniqueResponsibility
        && sameBirth(leaf->responsible,selected);
}
// These facts are independently collected/verified on the control thread, not
// inferred from audio or bundle name. No access to CoreAudio or permissions here.
struct FamilyAudioObject
{
    std::uint32_t object{};
    ProcessIdentity owner{};
    bool verifiedCurrent{};
};
inline std::vector<std::uint32_t> currentFamilyAudioObjects(
    const std::vector<FamilyNode>& nodes, const std::vector<FamilyAudioObject>& objects,
    ProcessIdentity selected, int helper, int host)
{
    std::vector<std::uint32_t> admitted;
    if (!allowedMember(nodes, selected, helper, host, selected.pid)) return admitted;
    for (const auto& object:objects)
    {
        if (!object.object || !object.verifiedCurrent) continue;
        if (std::count_if(objects.begin(),objects.end(),[&](const auto& other) {
            return other.object == object.object;
        }) != 1) continue;
        const auto* owner = uniqueNode(nodes,object.owner.pid);
        if (!owner || !sameBirth(owner->identity,object.owner)
            || owner->identity.parentPid != object.owner.parentPid
            || !allowedMember(nodes,selected,helper,host,object.owner.pid)) continue;
        admitted.push_back(object.object);
    }
    std::sort(admitted.begin(),admitted.end());
    return admitted;
}

// The picker's "audio is playing" mark. The same family rule the tap uses, over the objects that are
// running output now: a browser plays through a helper, not through the process shown in the list.
inline bool familyHasRunningOutput(const std::vector<FamilyNode>& nodes,
    const std::vector<FamilyAudioObject>& running, ProcessIdentity selected, int helper, int host)
{
    return !currentFamilyAudioObjects(nodes, running, selected, helper, host).empty();
}

enum class FamilyChange { retain, update, retire };
inline FamilyChange familyChange(bool currentRoot, bool permissionKnown,
    const std::vector<std::uint32_t>& oldObjects, const std::vector<std::uint32_t>& newObjects)
{
    // Missing current authority always retires. An empty set does not
    // authorize a global tap or a new permission request.
    const auto canonical = [](const auto& objects) {
        return (objects.empty() || objects.front() > 0)
            && std::adjacent_find(objects.begin(),objects.end(),std::greater_equal<std::uint32_t>{}) == objects.end();
    };
    if (!currentRoot || !permissionKnown || newObjects.empty()
        || !canonical(oldObjects) || !canonical(newObjects)) return FamilyChange::retire;
    return oldObjects == newObjects ? FamilyChange::retain : FamilyChange::update;
}

}
