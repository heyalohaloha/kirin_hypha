#pragma once
#include <algorithm>
namespace hypha::reference_ui {
struct CueTimelineRows { int labelHeight, trackHeight; };
// Keep the text and time geometry disjoint. A short area keeps the track
// visible instead of painting a time cursor through the label.
constexpr CueTimelineRows cueTimelineRows(int height, int preferredLabelHeight) noexcept {
    const auto h = std::max(0, height);
    const auto label = std::clamp(preferredLabelHeight, 0, std::max(0, h - 6));
    return {label, h-label};
}
}
