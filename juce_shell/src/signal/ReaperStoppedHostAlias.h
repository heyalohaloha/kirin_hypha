#pragma once
#include <string_view>
namespace hypha::signal_product {
// Windows host identity reads the stem (reaper64.exe -> reaper64). A match only
// permits a genuine REAPER device query or a host-specific stopped-audio hint.
inline constexpr bool reaper64WindowsLabel (std::string_view text, bool windows) noexcept
{
    if (! windows || (text.size() != 8 && text.size() != 12)) return false;
    const std::string_view expected = text.size() == 8 ? "reaper64" : "reaper64.exe";
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const auto c = text[i];
        if ((c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c) != expected[i]) return false;
    }
    return true;
}
// The same narrow name set applies to display and real device inquiry.
// Only Windows may supply its executable extension or 64-bit alias. This
// predicate does not authorize device geometry or stopped processing.
inline constexpr bool reaperVst3HostLabel (std::string_view text, bool windows) noexcept
{
    const auto canonical = windows && text.size() == 10 ? "reaper.exe" : "reaper";
    if (text.size() == std::string_view (canonical).size())
    {
        bool match = true;
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            const auto c = text[i];
            if ((c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c) != canonical[i])
            { match = false; break; }
        }
        if (match) return true;
    }
    return reaper64WindowsLabel (text, windows);
}
}
