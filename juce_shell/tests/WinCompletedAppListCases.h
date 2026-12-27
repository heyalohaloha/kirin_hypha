#pragma once
#include "../src/app_compare/WinCompletedAppList.h"
#include "../src/app_compare/PostHelperLifecycle.h"
#include <vector>

inline bool winCompletedListCases()
{
    using namespace hypha::app_compare;
    using Items = std::vector<int>;
    const auto check = [](auto fetch, WinListState expected, Items wanted)
    {
        Items result { 99 };
        return fetchCompletedWinAppList (result, fetch) == expected && result == wanted;
    };
    if (! check ([](bool& ok) { ok = true; return Items {}; }, WinListState::empty, {})) return false;
    if (! check ([](bool& ok) { ok = true; return Items { 3, 7 }; }, WinListState::ready, { 3, 7 })) return false;
    if (! check ([](bool& ok) { ok = false; return Items { 3 }; }, WinListState::failed, {})) return false;
    if (! check ([](bool& ok) -> Items { ok = true; throw 1; }, WinListState::failed, {})) return false;
    if (! check ([](bool&) -> Items { throw 1; }, WinListState::failed, {})) return false;
    using L = PostHelperLifecycle;
    L life;
    life.apply (5, L::Event::startVerified);
    if (life.apply (4, L::Event::appListFailed).phase != L::Phase::starting) return false;
    const auto failure = life.apply (5, L::Event::appListFailed);
    return failure.reason == L::Reason::appListFailed && failure.phase == L::Phase::retiring
        && (failure.actions & L::restoreA) != 0 && (failure.actions & L::retire) != 0;
}
