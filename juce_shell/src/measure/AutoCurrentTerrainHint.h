#pragma once
#include "AutoCurrentItemStatus.h"
#include <juce_graphics/juce_graphics.h>

namespace hypha::measure_face::current_item
{
// The terrain only shows the currently observed LEVEL × FREQ stimulus
// as a floor cue. It is not a measured/hoverable point or height.
inline std::optional<Tone> terrainCue (bool ordinaryBody, const std::optional<VisibleItem>& current) noexcept
{
    if (! ordinaryBody || ! current || current->item != Item::Gain || ! current->tone) return {};
    const auto& tone = *current->tone;
    if (! std::isfinite (tone.programHz) || tone.programHz < 20. || tone.programHz > 20000.
        || tone.stimulusCentiDbfs < -6000 || tone.stimulusCentiDbfs > 0) return {};
    return tone; // explicitly inside the existing floor; never clamp an unknown or off-graph value
}
inline void paintTerrainCue (juce::Graphics& g, juce::Rectangle<int> chart, juce::Point<float> p)
{
    if (! std::isfinite (p.x) || ! std::isfinite (p.y)) return;
    const juce::Rectangle<float> cue {p.x - 4.f, p.y - 4.f, 8.f, 8.f};
    if (! chart.toFloat().contains (cue)) return; // no clipping onto a false grid point
    const juce::Graphics::ScopedSaveState saved (g);
    g.setColour (juce::Colour {0xffedcf96}.withAlpha (0.42f));
    g.drawRoundedRectangle (cue, 1.5f, 1.f); // hollow: never a filled/selected point
}
}
