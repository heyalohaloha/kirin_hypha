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

// Reserve three integer digits so a crossing at −100 does not move the decimal point.
inline juce::String steadyTemplate (const juce::String& text, const juce::String& unit, bool signedValue,
                                   int integerDigits = 3)
{
    if (! text.containsChar ('.') || ! text.containsAnyOf ("0123456789")) return {};
    const auto digits = juce::String::repeatedString ("0", integerDigits) + "."
                      + juce::String::repeatedString ("0", text.fromLastOccurrenceOf (".", false, false).length());
    return signedValue || unit.startsWith ("LUFS") || unit.startsWith ("dBTP")
        ? juce::String::charToString (minusCodepoint) + digits : digits;
}

inline juce::Rectangle<float> steadyArea (juce::Rectangle<float> area, float shown, float widest) noexcept
{
    return area.translated (juce::jlimit (0.0f, juce::jmax (0.0f, area.getWidth() - shown) * 0.5f,
                                          (widest - shown) * 0.5f), 0.0f);
}

inline float boundWidth (const juce::Font& font, const juce::String& number, bool prefix)
{
    const auto mark = prefix ? symbolFontLike (font, boundCodepoint).getStringWidthFloat (sign())
                                 + font.getStringWidthFloat (" ") : 0.0f;
    return mark + tabularTextWidth (font, number);
}

inline float steadyBoundWidth (const juce::Font& font, const juce::String& number, bool prefix, int integerDigits = 3)
{
    const auto widest = steadyTemplate (number, {}, true, integerDigits);
    if (widest.isEmpty()) return 0.0f;
    return juce::jmax (boundWidth (font, number, prefix), boundWidth (font, widest, prefix));
}

struct Appearance
{
    juce::String unit;
    bool prefix = false;
};

inline bool needsPrefix (const juce::Font& unitFont, float width)
{
    return text_style::shownWidth (unitFont, lowerBoundUnit(), text_style::LabelPolicy::fixed) > width;
}

inline Appearance appearance (const juce::String& unit, const juce::String& lower,
                              const juce::Font& unitFont, float width)
{
    if (lower.isEmpty()) return { unit, false };
    return needsPrefix (unitFont, width) ? Appearance { unit, true } : Appearance { lowerBoundUnit(), false };
}

inline void paintUnit (juce::Graphics& g, const juce::String& unit, const juce::String& lower,
                       juce::Rectangle<float> area, juce::Justification alignment)
{
    text_style::drawText (g, unit, area, alignment, true,
        lower.isEmpty() ? text_style::LabelPolicy::localized : text_style::LabelPolicy::fixed);
}

inline void paintNumber (juce::Graphics& g, const juce::Font& numberFont,
                         const juce::String& ordinary, const juce::String& lower, bool prefix,
                         juce::Rectangle<float> area, juce::Justification alignment, int integerDigits = 3)
{
    // Use the same minus as the ordinary numeric faces when U+2212 is not in this face.
    const auto number = lower.startsWithChar (minusCodepoint) && ! sameFaceHasGlyph (numberFont, minusCodepoint)
        ? lower.replaceCharacter (minusCodepoint, '-') : lower;
    // The marker belongs to the reserved width even when the bound has only one digit.
    if (number.isNotEmpty() && alignment.testFlags (juce::Justification::horizontallyCentred))
        area = steadyArea (area, boundWidth (numberFont, number, prefix), steadyBoundWidth (numberFont, number, prefix, integerDigits));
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
