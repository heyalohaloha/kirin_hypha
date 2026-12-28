#pragma once

#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

// The message of a Hypha window, broken into lines here: by sentence first, then between phrases,
// never inside a word and never leaving one or two characters alone. A numbered list is set left,
// with the lines that continue an item indented under its words.
namespace hypha::dialog
{
struct Line
{
    juce::String text;
    int indent = 0;
};
// Measured and drawn as AlertWindow drew its message (a TextLayout), so the letters keep their look.
inline juce::AttributedString attributed (const juce::String& text, const juce::Font& font)
{
    juce::AttributedString words;
    words.append (text, font, COL_NORMAL);
    words.setWordWrap (juce::AttributedString::none);
    return words;
}
inline float widthOf (const juce::String& text, const juce::Font& font)
{
    juce::TextLayout layout;
    layout.createLayout (attributed (text, font), 4000.0f);
    float wide = 0.0f;
    for (const auto& line : layout) wide = juce::jmax (wide, line.getLineBounds().getWidth());
    return wide;
}
inline juce::Array<Line> linesOf (const juce::String& message, const juce::Font& font, int width)
{
    static const auto japaneseEnd = juce::String::fromUTF8 (u8"。？！");
    juce::Array<Line> lines;
    for (const auto& paragraph : juce::StringArray::fromLines (message))
    {
        const bool numbered = paragraph.length() > 3 && juce::CharacterFunctions::isDigit (paragraph[0])
                           && paragraph[1] == '.' && paragraph[2] == ' ';
        const int indent = numbered ? juce::roundToInt (std::ceil (font.getStringWidthFloat (paragraph.substring (0, 3)))) : 0;
        juce::StringArray sentences;
        int from = 0;
        for (int at = 0; at < paragraph.length(); ++at)
        {
            const bool ends = japaneseEnd.containsChar (paragraph[at])
                || ((paragraph[at] == '.' || paragraph[at] == '?') && paragraph[at + 1] == ' ' && ! (numbered && at == 1));
            if (ends)
            {
                sentences.add (paragraph.substring (from, at + 1));
                from = at + 1;
            }
        }
        if (from < paragraph.length()) sentences.add (paragraph.substring (from));
        juce::String line;
        const auto put = [&] (const juce::String& text) { lines.add ({ text.trim(), lines.isEmpty() || ! numbered
            || text.trim().startsWith (paragraph.substring (0, 3).trim()) ? 0 : indent }); };
        const auto room = [&] { return (float) (width - (numbered ? indent : 0)); };
        for (const auto& sentence : sentences)
        {
            if (widthOf ((line + sentence).trim(), font) <= room()) { line += sentence; continue; }
            if (line.isNotEmpty()) put (line);
            const auto parts = text_style::japaneseLines (sentence.trim(), font, room());
            for (int i = 0; i + 1 < parts.size(); ++i) put (parts[i]);
            line = parts[parts.size() - 1];
        }
        put (line);
    }
    return lines;
}

class Words : public juce::Component
{
public:
    static constexpr int widest = 500;
    Words (const juce::String& message, const juce::Font& used) : font (used), lines (linesOf (message, used, widest))
    {
        list = message.startsWith ("1. ");
        step = juce::roundToInt (font.getHeight() * (requiresJapaneseGlyphs (message) ? 1.5f : 1.05f));
        float wide = 0.0f;
        for (const auto& line : lines) wide = juce::jmax (wide, (float) line.indent + widthOf (line.text, font) + 4.0f);
        setInterceptsMouseClicks (false, false);
        setAccessible (false); // the window's description carries the words
        setSize (juce::jmax (280, juce::roundToInt (std::ceil (wide)) + 2), step * lines.size());
    }
    const juce::Array<Line>& shownLines() const noexcept { return lines; }
    bool isList() const noexcept { return list; }
    void paint (juce::Graphics& g) override
    {
        int y = 0;
        for (const auto& line : lines)
        {
            auto words = attributed (line.text, font);
            words.setJustification (list ? juce::Justification::centredLeft : juce::Justification::centred);
            words.draw (g, juce::Rectangle<int> (line.indent, y, getWidth() - line.indent, step).toFloat());
            y += step;
        }
    }

private:
    juce::Font font;
    juce::Array<Line> lines;
    bool list = false;
    int step = 0;
};
}
