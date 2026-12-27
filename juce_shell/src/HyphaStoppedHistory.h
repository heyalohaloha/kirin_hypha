#pragma once

#include "HyphaPresentationContext.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"
#include <juce_graphics/juce_graphics.h>

// When the transport stops, or a rest outlasts the Watch window, the pages with a six-second
// history (FREQ's field and landscape, LIVE, SHARP) keep what was measured on
// screen, dimmed to one shared level, and withdraw only the present: the live curve and the current
// values. What was measured stays a fact; only "now" has stopped. Nothing here changes a value.
namespace hypha::stopped_history
{
constexpr float opacity = 0.42f;

template <typename Paint>
void paintDimmed (juce::Graphics& g, Paint&& paint)
{
    g.beginTransparencyLayer (opacity);
    paint();
    g.endTransparencyLayer();
}

// The words for "now" beside a kept history: one row at the top of the plot, on a quiet plate, so
// they never lie across the measured line, and they say that the line is the last six seconds.
inline void paintNote (juce::Graphics& g, juce::Rectangle<float> plot, const presentation::Context& context,
                       const juce::String& status, bool signalActive)
{
    const auto font = monoFont (context, typography::TextRole::status, typography::Composition::visualization);
    const juce::String words = signalActive ? status : juce::String ("NO INPUT: LAST 6 SECONDS");
    const auto height = font.getHeight() * 1.6f;
    const auto width = juce::jmin (plot.getWidth() - 8.0f, text_style::shownWidth (font, words) + 20.0f);
    const auto plate = plot.withHeight (height).withSizeKeepingCentre (width, height).translated (0.0f, 6.0f);
    g.setColour (BG.withAlpha (0.82f));
    g.fillRoundedRectangle (plate, 4.0f);
    g.setColour (COL_TEXT_SECONDARY);
    g.setFont (labelFont (font, font.getHeight()));
    text_style::draw (g, words, plate.toNearestInt(), context, typography::TextRole::status,
                      juce::Justification::centred, 1, typography::Composition::visualization);
}
}
