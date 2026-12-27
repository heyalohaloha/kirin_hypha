#pragma once

namespace hypha::reference_ui::chart_first
{
constexpr int rowGap = 6, chartGap = 6, secondHeight = 24, firstChoiceWidth = 154;
// The 150% B body can lose a full notice line to the shell. Keep the controls and
// status intact, reclaiming only the surrounding vertical space.
constexpr bool compactChart (int width) noexcept { return width < 600; }
constexpr int controlsGapFor (int width) noexcept { return compactChart (width) ? 2 : rowGap; }
constexpr int chartTopGapFor (int width) noexcept { return compactChart (width) ? 4 : chartGap; }
constexpr int chartBottomGapFor (int width) noexcept { return compactChart (width) ? 0 : 5; }
constexpr int headerHeight = 26, plotInsetX = 10, plotInsetY = 5, frequencyRow = 16, summaryRow = 19;
constexpr int targetWidth (int width) noexcept { return width < 600 ? 110 : firstChoiceWidth; }
constexpr int detailsWidth (int width) noexcept { return width < 600 ? 64 : 76; }
constexpr int firstHeight (int width) noexcept { return width >= 900 ? 28 : 24; }
constexpr int roleWidth (int width) noexcept { return width >= 900 ? 80 : compactChart (width) ? 32 : 44; }
}
