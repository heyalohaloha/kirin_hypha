#pragma once
#include "HyphaIvoryVu.h"

namespace hypha::hybrid_vu::ivory
{
// True Peak の目盛の単位。目盛の段の左端（チャンネル名の下）に置き、目盛の字と重なる大きさでは出さない。
inline juce::Rectangle<float> peakUnitArea (juce::Rectangle<int> bounds, int channel,
                                            presentation::Context context)
{
    if (bounds.getWidth() < 600) return {};
    const auto half = peakHalf (bounds, channel);
    const auto font = peakLabelFont (context);
    const auto width = std::ceil (tabularTextWidth (font, "dBTP")) + 2.0f;
    const juce::Rectangle<float> area (half.getX(), half.getBottom() - font.getHeight() - layoutScale (bounds),
                                       width, font.getHeight());
    for (const auto& label : peakLabels (bounds, channel, context))
        if (label.area.expanded (4.0f, 0.0f).intersects (area)) return {};
    return area;
}
}
