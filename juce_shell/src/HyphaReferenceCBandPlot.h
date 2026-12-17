#pragma once

#include "HyphaPresentationContext.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace hypha::reference_ui
{
struct State;
namespace c_band_plot
{
float logX (double frequency, double minimum, double maximum, juce::Rectangle<float> area);
void paintInsideCBands (juce::Graphics&, juce::Rectangle<float>, const State&, presentation::Context);
}
}
