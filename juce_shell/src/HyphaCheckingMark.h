#pragma once
#include "HyphaTheme.h"
#include <cmath>

// A small turning arc beside the "checking" sentence, so a short wait reads as work in progress.
// phase < 0 draws nothing and takes no room. Presentation only.
namespace hypha::checking_mark
{
inline constexpr int room (int phase) noexcept { return phase < 0 ? 0 : 20; }
inline int phaseAt (double milliseconds) noexcept { return static_cast<int> (milliseconds / 125.0) & 7; }
inline juce::Rectangle<int> paint (juce::Graphics& g, juce::Rectangle<int> area, int phase)
{
    if (phase < 0) return area;
    const auto box = area.removeFromLeft (room (phase)).toFloat().withSizeKeepingCentre (12.0f, 12.0f);
    const auto start = juce::MathConstants<float>::twoPi * static_cast<float> (phase) / 8.0f;
    juce::Path arc;
    arc.addCentredArc (box.getCentreX(), box.getCentreY(), 6.0f, 6.0f, 0.0f,
                       start, start + juce::MathConstants<float>::pi * 1.5f, true);
    const juce::Graphics::ScopedSaveState save (g);
    g.setColour (juce::Colour { 0xffe0bd7e });
    g.strokePath (arc, juce::PathStrokeType (2.0f));
    return area;
}
}
