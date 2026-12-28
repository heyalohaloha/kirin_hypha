#pragma once

#include "HyphaKeyLight.h"
#include "HyphaSurfaceMaterial.h"

namespace hypha::comparison_surface
{
// Comparison instructions and anonymous listening are quiet forms, not observation plots.
// Their recessed body shares the page material; only the raised controls catch the key light.
inline void paintQuietBody (juce::Graphics& g, juce::Rectangle<float> area,
                            float fillAlpha = 0.94f, float corner = 7.0f)
{
    surface_material::paintPanel (g, area, fillAlpha, corner);
}

// The quiet frame runs 10 px inside the screen.
inline juce::Rectangle<float> frameFor (const juce::Component& component)
{
    return component.getLocalBounds().toFloat().reduced (10.0f);
}

inline juce::Rectangle<float> paintScreen (juce::Graphics& g, const juce::Component& component,
                                           juce::Rectangle<float> area)
{
    const key_light::Scope light (component);
    g.fillAll (BG);
    paintQuietBody (g, area);
    return area;
}

inline juce::Rectangle<float> paintScreen (juce::Graphics& g, const juce::Component& component)
{
    return paintScreen (g, component, frameFor (component));
}
}
