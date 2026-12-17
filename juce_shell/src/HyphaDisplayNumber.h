#pragma once

#include <juce_core/juce_core.h>

namespace hypha::display_number
{
// Display only; never use in a parser, preference token or serialized number.
inline juce::String withMinus (juce::String digits)
{
    return digits.startsWithChar ('-') ? juce::String::fromUTF8 (u8"−") + digits.substring (1) : digits;
}
}
