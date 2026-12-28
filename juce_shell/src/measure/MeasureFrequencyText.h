#pragma once
#include "../HyphaDisplayNumber.h"
#include "../HyphaLanguage.h"
#include <cmath>

namespace hypha::measure_face
{
// Existing SIGNAL 0.1 Hz fact precision preserved across the kHz boundary.
// Axis stem uses compact k; an observed AUTO card shows the full Hz/kHz unit.
inline juce::String measuredFrequencyText (double hz, bool compactStem)
{
    if (! std::isfinite (hz) || hz < 0.0 || hz > 1.0e8)
        return juce::String::fromUTF8 (u8"—");
    const auto roundedHz = display_decimal::rounded (hz, 1);
    if (roundedHz == 0.0) return compactStem ? "<0.1" : "<0.1 Hz";
    const bool kilo = roundedHz >= 1000.0;
    auto text = display_number::fixedAscii (roundedHz / (kilo ? 1000.0 : 1.0), kilo ? 4 : 1);
    if (text.containsChar ('.')) text = text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    return text + (compactStem ? (kilo ? "k" : "") : (kilo ? " kHz" : " Hz"));
}
// The place of a change, in three figures: 999.8 is 1 kHz and 1016 is 1.02 kHz, while 24.9, 31.5 and 315 keep
// their own names. A step of 10 Hz would call the first of them 20 Hz, which is another point of the sweep.
inline juce::String measuredPlaceText (double hz)
{
    if (! std::isfinite (hz) || hz <= 0.0) return measuredFrequencyText (hz, false);
    const auto step = std::pow (10.0, std::floor (std::log10 (hz)) - 2.0);
    return measuredFrequencyText (std::round (hz / step) * step, false);
}
// Whose sound a sentence is about, said only where it may not hold for the right side too.
inline juce::String sidedWords (const juce::String& said, bool leftOnly)
{
    return said.isEmpty() || ! leftOnly ? said
        : i18n::tr ("Left (L):") + (i18n::current() == i18n::Language::japanese ? "" : " ") + said;
}
}
