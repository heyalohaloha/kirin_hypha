#pragma once
#include <cstddef>
#include <optional>
namespace hypha::pair_repair
{
// The live registry's 32-entry buffer may be truncated at capacity. An
// unavailable or ambiguous list never offers a one-click exact rebind.
template <class Range, class Id, class Available>
std::optional<std::size_t> uniqueMissingRepairIndex(const Range& candidates, const Id& old,
                                                    std::size_t claims, Available available)
{
    if (old == Id{} || candidates.size() == 0 || candidates.size() >= 32 || claims >= 32) return {};
    std::optional<std::size_t> result;
    std::size_t index = 0;
    for (const auto& c : candidates)
    {
        if (c.instanceId == old || c.instanceId == Id{}) return {};
        // A malformed/duplicate identity makes the snapshot ambiguous, even if
        // only one entry is marked available. Do not guess the exact instance.
        std::size_t copies = 0;
        for (const auto& other : candidates)
            if (other.instanceId == c.instanceId) ++copies;
        if (copies != 1) return {};
        if (available(c))
        {
            if (result) return {};
            result = index;
        }
        ++index;
    }
    return result;
}
}
