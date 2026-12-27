#pragma once

#include <array>
#include <juce_graphics/juce_graphics.h>

#include "HyphaPresentationContext.h"

namespace hypha::psb_painter
{
constexpr std::size_t bandCount = 20;

struct State
{
    const std::array<double, bandCount>& values;
    bool available = false;
    bool delta = false;
    int hoverBand = -1;
    juce::String unavailableText = "PSB WARMING";
    presentation::Context presentation = presentation::defaultContext();
    const std::array<double, bandCount>* drawn = nullptr;
    double drawnCeiling = 0;
    bool held = false;
};

void paint (juce::Graphics&, juce::Rectangle<float>, const State&);
void paintSubviewToggle (juce::Graphics&, juce::Rectangle<float>, bool psbSelected,
                         presentation::Context);
juce::Rectangle<float> windowBounds (juce::Rectangle<float> componentBounds, presentation::Context);
juce::Rectangle<float> dataBounds (juce::Rectangle<float> componentBounds, presentation::Context);
int bandAt (juce::Rectangle<float> componentBounds, juce::Point<float>, presentation::Context) noexcept;
}
