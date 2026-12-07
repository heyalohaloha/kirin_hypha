#pragma once

#include <juce_core/juce_core.h>
#include <cmath>

namespace hypha::observatory::level_value_text
{
inline juce::String valueText (double value, int decimals, bool signedValue)
{
    if (! std::isfinite (value))
        return "---";
    return (signedValue && value >= 0.0 ? "+" : "") + juce::String (value, decimals);
}

// Numeric facts and other displays keep the exact input; only LEVEL delta displays at one decimal.
inline double levelDeltaDisplayValue (double value)
{
    return std::isfinite (value) && (value == 0.0 || juce::String (value, 1) == "-0.0") ? 0.0 : value;
}
}
