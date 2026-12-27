#pragma once
namespace hypha::measure_face
{
inline constexpr int categoryCount = 6;
inline constexpr int minimumOverviewLine = 15;
// The least height of a category card before any result: its name over its dash (4 + 6 + 12 + 15).
inline constexpr int overviewCardMinimum = 37;
constexpr bool compactCategoryOverview (int railHeight, int fullRowHeight) noexcept
{
    return railHeight < categoryCount * fullRowHeight;
}
constexpr bool categoryOverviewFits (int railHeight) noexcept
{
    return railHeight >= categoryCount * minimumOverviewLine;
}
// Fit an ordinary footer while preserving the rightmost MENU hit area. Live
// compare still uses its existing independent action selection and safety rail.
constexpr int fitFooterSlot (int desired, int remaining, int desiredRemaining) noexcept
{
    return desiredRemaining <= remaining ? desired
         : desiredRemaining > 0 ? desired * remaining / desiredRemaining : 0;
}
}
