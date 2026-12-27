#pragma once
// One measured delay, in samples. The decimals are said only where the measurement
// proved them: otherwise the nearest whole sample, marked as about.
#include "../HyphaDisplayNumber.h"
#include "../HyphaLanguage.h"
#include <cmath>
namespace hypha::signal_product
{
inline juce::String delayText (double samples, bool wholeOnly)
{
    if (! wholeOnly) return hypha::display_number::fixedAscii (samples, 2) + " samples";
    const auto about = i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"約 ") : juce::String ("about ");
    return about + hypha::display_number::fixedAscii (std::round (samples), 0) + " samples";
}
}
