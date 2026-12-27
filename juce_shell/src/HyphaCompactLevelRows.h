#pragma once

#include "HyphaMaximumPeakDisplay.h"
#include "HyphaTextStyle.h"
#include "HyphaBoundedText.h"
#include "HyphaTheme.h"

namespace hypha::observatory::compact_level_rows
{
inline void paintRow (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& key,
                      const juce::String& value, const juce::String& unit, const juce::String& bound,
                      bool available, presentation::Context context, const juce::String& reason,
                      bool includesMaxTp)
{
    auto columns = area.reduced (10, 0);
    const auto name = columns.removeFromLeft (columns.getWidth() / 3);
    const auto unitBox = columns.removeFromRight (columns.getWidth() / 3);
    g.setColour (COL_TEXT_SECONDARY);
    g.setFont (labelFont (context, typography::TextRole::metricLabel, typography::Composition::facts));
    text_style::drawText (g, key, name, juce::Justification::centredLeft);
    if (reason.isNotEmpty())
    {
        g.setColour (COL_MUTED);
        bounded_text::metricState (g, reason, columns.getUnion (unitBox).toFloat(), context,
                                   typography::TextRole::secondaryValue, juce::Justification::centred);
        return;
    }
    g.setColour (available ? COL_OBSERVATORY_VALUE : COL_MUTED);
    const auto unitFont = labelFont (context, typography::TextRole::unit, typography::Composition::facts);
    const auto peak = maximum_peak_display::appearance (unit, bound, unitFont, static_cast<float> (unitBox.getWidth()));
    const auto numberFont = monoFont (context, typography::TextRole::primaryValue, typography::Composition::facts);
    // 3 行は同じ幅の席に右をそろえて置く（符号の有る行と無い行で小数点の位置がずれない）。
    const auto shown = bound.isEmpty() ? value : bound;
    auto numberBox = columns.reduced (3, 0).toFloat();
    auto place = juce::Justification (juce::Justification::centred);
    // Keep all three decimal points aligned when the MAX TP marker appears or disappears.
    const bool reserveMark = includesMaxTp && maximum_peak_display::needsPrefix (unitFont, static_cast<float> (unitBox.getWidth()));
    const auto needed = maximum_peak_display::steadyBoundWidth (numberFont, shown, reserveMark);
    if (needed > 0.0f)
    {
        numberBox = numberBox.withSizeKeepingCentre (needed, numberBox.getHeight());
        place = juce::Justification::centredRight;
    }
    maximum_peak_display::paintNumber (g, numberFont, value, bound, peak.prefix, numberBox, place);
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
