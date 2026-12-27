#pragma once

namespace hypha::app_compare
{
enum class WinListState { failed, empty, ready };

// A successful EnumWindows receipt is provisional until enrichment, sorting,
// and publication of the *whole* result have also returned.
template<class Sources, class Fetch>
WinListState fetchCompletedWinAppList (Sources& result, Fetch&& fetch) noexcept
{
    result.clear();
    try
    {
        bool nativeComplete = false;
        auto fresh = fetch (nativeComplete);
        if (! nativeComplete)
            return WinListState::failed;
        result.swap (fresh);
        return result.empty() ? WinListState::empty : WinListState::ready;
    }
    catch (...)
    {
        return WinListState::failed;
    }
}
}
