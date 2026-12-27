#pragma once
#include "../HyphaDisplayNumber.h"
#include "../HyphaLanguage.h"
#include "ProductLimitReading.h"
#include "ProductDelayText.h"
namespace hypha::signal_product
{
// Only the upper bound is known. The caller selects the receipt domain.
inline juce::String floorText (double bound)
{
    const auto upper = limit_reading::upperTenths (bound);
    if (! upper) return i18n::current() == i18n::Language::japanese
        ? juce::String::fromUTF8 (u8"測定限界より小さい") : juce::String ("below the measurement limit");
    const auto number = hypha::display_number::fixedAscii (*upper, 1);
    return i18n::current() == i18n::Language::japanese
        ? number + juce::String::fromUTF8 (u8" dB 以下（測定限界）")
        : juce::String::fromUTF8 (u8"≤ ") + number + " dB (limit)";
}
}
