#pragma once

#include <juce_core/juce_core.h>
#include <cmath>

namespace hypha::observatory::level_value_text
{
inline juce::String valueText (double value, int decimals, bool signedValue)
{
    if (! std::isfinite (value))
        return "---";
    // An exact signed zero is not a negative difference. Keep nonzero values unchanged.
    const auto displayValue = signedValue && value == 0.0 ? 0.0 : value;
    return (signedValue && displayValue >= 0.0 ? "+" : "") + juce::String (displayValue, decimals);
}

// Numeric facts and other displays keep the exact input; only LEVEL delta displays at one decimal.
inline double levelDeltaDisplayValue (double value)
{
    return std::isfinite (value) && (value == 0.0 || juce::String (value, 1) == "-0.0") ? 0.0 : value;
}
}
