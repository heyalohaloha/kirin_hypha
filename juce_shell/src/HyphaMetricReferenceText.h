#pragma once
#include "HyphaMetricNeedle.h"
#include "HyphaTextStyle.h"

namespace hypha::metric_face
{
inline constexpr auto comparisonWaitDetail = "Preparing comparison (about 3 s)";

inline bool comparisonWaiting (const metric_needle::Frame& frame) noexcept
{
    return frame.face == metric_needle::Face::psr && frame.status == metric_needle::Status::ready
        && std::isfinite (frame.median) && frame.liveWindowPending;
}

inline juce::String liveValueText (const metric_needle::Frame& frame, const char* side,
    double value, const juce::String& ordinary, const juce::Font& font, float width)
{
    if (! comparisonWaiting (frame) || std::isfinite (value)) return ordinary;
    const auto pending = juce::String (side) + " " + text_style::shownText ("PREPARING");
    // Do not shrink or clip a wait label; the existing full help remains available.
    return text_style::shownWidth (font, pending, text_style::LabelPolicy::fixed) + 3.0f <= width
        ? pending : ordinary;
}
}
