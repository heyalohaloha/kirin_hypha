#pragma once

#include "HyphaHybridVuPainter.h"

namespace hypha::hybrid_vu::ivory_painter
{
void makeIvoryField (juce::Graphics&, juce::Rectangle<int>, const juce::Image&);
void paintIvoryField (juce::Graphics&, juce::Rectangle<int>, const juce::Image&);
void paintIvoryRails (juce::Graphics&, juce::Rectangle<int>, const State&);
void paintDialLayer (juce::Graphics&, juce::Rectangle<int>, const State&, bool captions);
void paint (juce::Graphics&, juce::Rectangle<int>, const State&);
}
