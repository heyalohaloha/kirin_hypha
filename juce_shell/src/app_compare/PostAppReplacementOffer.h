#pragma once
#include "WinCompletedAppList.h"
#include "PostHelperLifecycle.h"
#include <cstddef>
#include <cstdint>
#include <optional>

namespace hypha::app_compare
{
// Choosing a list entry is a UI intent, not evidence of source identity or audio.
struct PostAppReplacementOffer
{
    std::uint64_t generation = 0;
    std::int64_t pid = 0;
    constexpr bool matches(PostAppReplacementOffer current) const noexcept
    {
        return generation != 0 && pid > 1 && generation == current.generation && pid == current.pid;
    }
    static constexpr PostHelperLifecycle::Reason failure(WinListState list, bool departed = false) noexcept
    {
        using Reason = PostHelperLifecycle::Reason;
        if (list == WinListState::failed) return Reason::appListFailed;
        if (list == WinListState::empty) return Reason::noEligibleAppListed;
        return departed ? Reason::closed : Reason::none;
    }
    constexpr std::optional<std::size_t> row(int item, std::size_t size) const noexcept
    {
        if (item <= 0 || static_cast<std::size_t>(item) > size) return {};
        return static_cast<std::size_t>(item - 1);
    }
};
}
