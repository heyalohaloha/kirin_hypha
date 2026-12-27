#pragma once
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

namespace hypha::bounded_text
{
inline juce::Font fitFont (const juce::Font& font, float room, float wanted)
{
    const auto height = font.getHeight();
    const auto fitted = wanted > room && wanted > 0.0f ? height * room / wanted : height;
    return labelFont (font, juce::jmax (11.0f, fitted));
}

inline void metricState (juce::Graphics& g, const juce::String& state,
                         juce::Rectangle<float> area, presentation::Context context,
                         typography::TextRole role, juce::Justification justification)
{
    const auto text = text_style::shownText (state);
    const auto base = displayTextFont (text, context, role, typography::Composition::facts);
    const auto face = labelFont (base, juce::jmin (area.getHeight(), base.getHeight()));
    const auto font = fitFont (face, area.getWidth(), tabularTextWidth (face, text));
    const juce::Graphics::ScopedSaveState saved (g);
    if (tabularTextWidth (font, text) <= area.getWidth() + 0.01f)
    {
        drawTabularText (g, font, text, area, justification);
        return;
    }

    // The narrow status cells have room for whole lines without extra leading.
    juce::StringArray lines;
    auto rest = text;
    while (rest.isNotEmpty())
    {
        auto end = rest.length();
        while (end > 1 && font.getStringWidthFloat (rest.substring (0, end)) > area.getWidth()) --end;
        if (end < rest.length() && ! requiresJapaneseGlyphs (rest))
        {
            const auto space = rest.substring (0, end + 1).lastIndexOfChar (' ');
            if (space > 0) end = space;
        }
        lines.add (rest.substring (0, end).trimEnd());
        rest = rest.substring (end).trimStart();
    }
    const auto height = font.getHeight();
    area.removeFromTop (juce::jmax (0.0f, (area.getHeight() - lines.size() * height) * 0.5f));
    for (const auto& line : lines)
        text_style::drawMeasured (g, line, area.removeFromTop (height), font, justification);
}
}
