#pragma once

#include <juce_core/juce_core.h>
#include <cmath>
#include "HyphaDisplayDecimal.h"
#include <iomanip>
#include <locale>
#include <sstream>

namespace hypha::display_number
{
// Display only; never use in a parser, preference token or serialized number.
inline juce::String withMinus (juce::String digits)
{
    // "---" says that there is no value; it is no negative number.
    return digits.startsWithChar ('-') && ! digits.startsWith ("--") ? juce::String::fromUTF8 (u8"−") + digits.substring (1) : digits;
}

// Shared for existing ASCII sign / negative-zero labels. Only the decimal spelling changes.
inline juce::String fixedAscii (double value, int digits)
{
    if (! std::isfinite (value)) return juce::String::fromUTF8 (u8"—");
    const auto rounded = display_decimal::rounded (value, digits);
    std::ostringstream formatted;
    formatted.imbue (std::locale::classic());
    if (digits >= 0)
        formatted << std::fixed << std::setprecision (digits);
    formatted << rounded;
    return juce::String (formatted.str());
}

// Render only. Drop the minus only if the formatted value actually denotes
// zero, not before formatting and never in the value stored in a result.
inline juce::String fixed (double value, int digits)
{
    if (! std::isfinite (value)) return juce::String::fromUTF8 (u8"—");
    auto text = fixedAscii (value, digits);
    if (text.startsWithChar ('-') && text.getDoubleValue() == 0.0) return text.substring (1);
    return withMinus (text);
}

// A difference: + or the minus sign as the screen writes it, none when it reads zero.
inline juce::String signedFixed (double value, int digits)
{
    const auto text = fixed (value, digits);
    return value > 0. && text.containsAnyOf ("123456789") ? "+" + text : text;
}
}
