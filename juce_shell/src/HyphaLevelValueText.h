#pragma once
#include "HyphaDisplayNumber.h"

#include <juce_core/juce_core.h>
#include <cmath>
#include "HyphaDisplayDecimal.h"

namespace hypha::observatory::level_value_text
{
inline juce::String valueText (double value, int decimals, bool signedValue)
{
    if (! std::isfinite (value))
        return "---";
    // Choose the sign after presentation-only rounding, including rounded-to-zero values.
    const auto displayValue = display_decimal::rounded (value, decimals);
    return (signedValue && displayValue >= 0.0 ? "+" : "") + hypha::display_number::fixedAscii (displayValue, decimals);
}

// Numeric facts and other displays keep the exact input; only LEVEL delta displays at one decimal.
inline double levelDeltaDisplayValue (double value)
{
    return std::isfinite (value) && display_decimal::rounded (value, 1) == 0.0 ? 0.0 : value;
}
}
