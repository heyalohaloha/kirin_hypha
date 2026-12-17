#pragma once

#include "HyphaMaximumPeakDisplay.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

namespace hypha::observatory::compact_level_rows
{
inline void paintRow (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& key,
                      const juce::String& value, const juce::String& unit, const juce::String& bound,
                      bool available, presentation::Context context)
{
    auto columns = area.reduced (10, 0);
    const auto name = columns.removeFromLeft (columns.getWidth() / 3);
    const auto unitBox = columns.removeFromRight (columns.getWidth() / 3);
    g.setColour (COL_TEXT_SECONDARY);
    g.setFont (labelFont (context, typography::TextRole::metricLabel, typography::Composition::facts));
    text_style::drawText (g, key, name, juce::Justification::centredLeft);
    g.setColour (available ? COL_OBSERVATORY_VALUE : COL_MUTED);
    const auto unitFont = labelFont (context, typography::TextRole::unit, typography::Composition::facts);
    const auto peak = maximum_peak_display::appearance (unit, bound, unitFont, static_cast<float> (unitBox.getWidth()));
    maximum_peak_display::paintNumber (g, monoFont (context, typography::TextRole::primaryValue,
        typography::Composition::facts), value, bound, peak.prefix, columns.reduced (3, 0).toFloat(),
        juce::Justification::centred);
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (context, typography::TextRole::unit, typography::Composition::facts));
    maximum_peak_display::paintUnit (g, peak.unit, bound, unitBox.toFloat(), juce::Justification::centredRight);
}

inline juce::Rectangle<int> take (juce::Rectangle<int>& area, int left)
{
    const auto row = area.removeFromTop (area.getHeight() / left);
    return row.reduced (4, 1);
}
}
