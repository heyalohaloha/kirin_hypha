#pragma once
namespace hypha::live_compare {
// A normal (depth-change zero) track may itself be inside a folder. Its main send then
// goes to that folder, not directly to the master. Accept only a freshly known root track.
inline constexpr bool reaperDirectMainSend(bool parentApiAvailable, bool hasParent,
                                           double mainSend, double depthChange) noexcept
{
    return parentApiAvailable && !hasParent && mainSend == 1.0 && depthChange == 0.0;
}
}
