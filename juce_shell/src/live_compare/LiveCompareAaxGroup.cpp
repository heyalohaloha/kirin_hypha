#include "LiveCompareAaxGroup.h"

#include <map>
#include <mutex>

namespace hypha::live_compare
{
namespace
{
std::mutex& registryLock() noexcept
{
    static std::mutex lock;
    return lock;
}

std::map<std::uint64_t, int>& registry() noexcept
{
    static std::map<std::uint64_t, int> members;
    return members;
}
}

void AaxGroupMembership::assign (std::uint64_t group, bool known)
{
    const std::lock_guard<std::mutex> guard (registryLock());
    auto& members = registry();
    if (isKnown.load (std::memory_order_relaxed))
        if (const auto it = members.find (id); it != members.end() && --it->second <= 0)
            members.erase (it);
    id = known ? group : 0;
    if (known) ++members[id];
    isKnown.store (known, std::memory_order_release);
}

AaxGroupMembership::Status AaxGroupMembership::status() const noexcept
{
    if (! isKnown.load (std::memory_order_acquire)) return Status::unknown;
    const std::lock_guard<std::mutex> guard (registryLock());
    if (! isKnown.load (std::memory_order_relaxed)) return Status::unknown;
    const auto it = registry().find (id);
    if (it == registry().end() || it->second <= 0) return Status::unknown;
    return it->second == 1 ? Status::single : Status::multiple;
}
}
