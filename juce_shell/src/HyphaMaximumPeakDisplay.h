#pragma once

#include "HyphaLanguage.h"
#include "HyphaTextStyle.h"

namespace hypha::observatory::maximum_peak_display
{
constexpr juce::juce_wchar boundCodepoint = 0x2265;
constexpr juce::juce_wchar minusCodepoint = 0x2212;

inline juce::String sign() { return juce::String::charToString (boundCodepoint); }

inline juce::String lowerBoundUnit()
{
    return i18n::tr ("dBTP or above");
}

struct Appearance
{
    juce::String unit;
    bool prefix = false;
};

inline Appearance appearance (const juce::String& unit, const juce::String& lower,
                              const juce::Font& unitFont, float width)
{
    if (lower.isEmpty()) return { unit, false };
    const auto full = lowerBoundUnit();
    return text_style::shownWidth (unitFont, full, text_style::LabelPolicy::fixed) <= width
        ? Appearance { full, false } : Appearance { unit, true };
}

inline void paintUnit (juce::Graphics& g, const juce::String& unit, const juce::String& lower,
                       juce::Rectangle<float> area, juce::Justification alignment)
{
    text_style::drawText (g, unit, area, alignment, true,
        lower.isEmpty() ? text_style::LabelPolicy::localized : text_style::LabelPolicy::fixed);
}

inline void paintNumber (juce::Graphics& g, const juce::Font& numberFont,
                         const juce::String& ordinary, const juce::String& lower, bool prefix,
                         juce::Rectangle<float> area, juce::Justification alignment)
{
    // Use the same minus as the ordinary numeric faces when U+2212 is not in this face.
    const auto number = lower.startsWithChar (minusCodepoint) && ! sameFaceHasGlyph (numberFont, minusCodepoint)
        ? lower.replaceCharacter (minusCodepoint, '-') : lower;
    if (! prefix)
    {
        drawTabularText (g, numberFont, number.isEmpty() ? ordinary : number, area, alignment);
        return;
    }

    const auto glyphFont = symbolFontLike (numberFont, boundCodepoint);
    const auto glyph = sign();
    const auto signWidth = glyphFont.getStringWidthFloat (glyph);
    const auto gap = numberFont.getStringWidthFloat (" ");
    const auto numberWidth = tabularTextWidth (numberFont, number);
    const auto width = signWidth + gap + numberWidth;
    if (alignment.testFlags (juce::Justification::horizontallyCentred))
        area.setX (area.getX() + (area.getWidth() - width) * 0.5f);
    else if (alignment.testFlags (juce::Justification::right))
        area.setX (area.getRight() - width);
    area.setWidth (width);
    g.setFont (symbolFontLike (numberFont, boundCodepoint));
    text_style::drawText (g, glyph, area.removeFromLeft (signWidth + 0.5f),
                          juce::Justification::centred, false, text_style::LabelPolicy::fixed);
    area.removeFromLeft (gap - 0.5f);
    drawTabularText (g, numberFont, number, area, juce::Justification::centred);
}
}
