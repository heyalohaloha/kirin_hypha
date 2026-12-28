#pragma once

#include "HyphaTextStyle.h"
#include "HyphaPaintMemo.h"
#include <algorithm>
#include <cmath>

// An opt-in for MEASURE's stopped guidance alone. Keep the ordinary text path for
// every unchanged sentence, for normal status messages, and for all other screens.
namespace hypha::text_style::stop_reason
{
struct Plan
{
    juce::StringArray before, lines;
    bool changed() const noexcept { return before != lines; }
};

inline bool wordChar (juce::juce_wchar c)
{
    return juce::CharacterFunctions::isLetterOrDigit (c);
}

inline int tailUnits (const juce::String& line, bool japanese)
{
    int count = 0;
    bool tokenHasLetter = false;
    for (const auto c : line)
    {
        const auto content = wordChar (c) || (c >= 0x3041 && c <= 0x30fa)
            || (c >= 0x3400 && c <= 0x9fff) || c == 0x3005 || (c >= 0xff10 && c <= 0xff19);
        if (japanese) count += content ? 1 : 0;
        else if (juce::CharacterFunctions::isWhitespace (c))
        {
            count += tokenHasLetter ? 1 : 0;
            tokenHasLetter = false;
        }
        else tokenHasLetter |= content;
    }
    return count + (tokenHasLetter ? 1 : 0);
}

inline juce::StringArray ordinaryLines (const juce::String& shown, const juce::Font& font, int width)
{
    if (requiresJapaneseGlyphs (shown))
        return japaneseLines (shown, nativeTextFontLike (font), static_cast<float> (width));
    juce::AttributedString text;
    text.append (shown, font, juce::Colours::white);
    juce::TextLayout layout;
    layout.createLayout (text, static_cast<float> (width));
    juce::StringArray lines;
    for (int row = 0; row < layout.getNumLines(); ++row)
    {
        const auto range = layout.getLine (row).stringRange;
        lines.add (shown.substring (range.getStart(), range.getEnd()).trim());
    }
    return lines;
}

inline bool naturalBoundary (const juce::String& text, int at, bool japanese)
{
    const auto a = text[at - 1], b = text[at];
    const auto spaced = juce::CharacterFunctions::isWhitespace (a)
                     || juce::CharacterFunctions::isWhitespace (b);
    static const auto open = juce::String::fromUTF8 (u8"「『（【〔〈《([");
    static const auto closing = juce::String::fromUTF8 (
        u8"、。，．・：；？！ー」』）】〕〉》…‥ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ\u3099\u309A,.)]!?:;");
    const auto left = text.substring (0, at).trimEnd(), right = text.substring (at).trimStart();
    if (left.isEmpty() || right.isEmpty() || open.containsChar (left.getLastCharacter())
        || closing.containsChar (right[0])) return false;
    if (spaced) return true;
    if (! japanese) return false;
    static const auto clause = juce::String::fromUTF8 (u8"、。；！？）」");
    // Exact breaks after particles and existing clause ends. Do not split Latin
    // words, numeric runs, katakana words, or protected units such as PRE/POST.
    static const auto particles = juce::String::fromUTF8 (u8"はがをにへでとのも");
    const auto stemChar = at > 1 ? text[at - 2] : 0;
    const auto stem = (stemChar >= 0x3400 && stemChar <= 0x9fff)
                   || (stemChar >= 0x30a1 && stemChar <= 0x30fa);
    return clause.containsChar (a) || (stem && particles.containsChar (a))
        || (at >= 2 && text.substring (at - 2, at) == juce::String::fromUTF8 (u8"まで"));
}

inline Plan computeParagraph (const juce::String& shown, const juce::Font& font,
                       int originalWidth, int availableWidth)
{
    const auto jp = requiresJapaneseGlyphs (shown);
    const auto minimum = jp ? 3 : 2;
    Plan plan;
    plan.before = ordinaryLines (shown, font, originalWidth);
    plan.lines = plan.before;
    if (plan.before.size() < 2 || tailUnits (plan.before[plan.before.size() - 1], jp) >= minimum || shown.length() > 320)
        return plan;

    // Preserve all but the last two rows exactly. Recover their original range
    // before choosing a boundary; never concatenate the extracted strings with
    // an assumed separator or lose an English space preceding a suffix.
    int offset = 0;
    for (int i = 0; i < plan.before.size() - 2; ++i)
    {
        while (offset < shown.length() && juce::CharacterFunctions::isWhitespace (shown[offset])) ++offset;
        if (! shown.substring (offset).startsWith (plan.before[i])) return plan;
        offset += plan.before[i].length();
    }
    const auto end = shown.substring (offset).trim();
    const auto face = jp ? nativeTextFontLike (font) : font;
    const auto width = static_cast<float> (availableWidth);
    const auto first = plan.lines.size() - 2;
    // If the chosen visual inset caused the orphan, let both rows share the
    // full real area, but never increase their allocated height.
    if (face.getStringWidthFloat (end) <= width)
    {
        plan.lines.set (first, end);
        plan.lines.remove (first + 1);
        return plan;
    }
    float best = width + 1.0f;
    for (int i = 1; i < end.length(); ++i)
    {
        if (! naturalBoundary (end, i, jp)) continue;
        const auto left = end.substring (0, i).trimEnd(), right = end.substring (i).trimStart();
        if (tailUnits (left, jp) < minimum || tailUnits (right, jp) < minimum) continue;
        const auto a = face.getStringWidthFloat (left), b = face.getStringWidthFloat (right);
        const auto uneven = std::abs (a - b);
        if (a > width || b > width || uneven >= best) continue;
        plan.lines.set (first, left);
        plan.lines.set (first + 1, right);
        best = uneven;
    }
    return plan;
}

inline Plan paragraph (const juce::String& shown, const juce::Font& font,
                       int originalWidth, int availableWidth)
{
    using Rows = PaintMemo<std::tuple<juce::String, juce::Font, int, int>, Plan, 12>;
    const auto rows = kept_art::memo<Rows> (kept_art::Item::stopReasonRows);
    return rows->get ({ shown, font, originalWidth, availableWidth }, shown.length() <= 320,
                      [&] { return computeParagraph (shown, font, originalWidth, availableWidth); });
}

// Measure both paths before reserving a band: the ordinary renderer includes
// its own leading, while the balanced painter below lays out explicit rows.
inline int completeHeight (const juce::String& shown, const juce::Font& font, int width)
{
    if (shown.isEmpty() || width <= 0) return 0;
    const auto jp = requiresJapaneseGlyphs (shown);
    const auto face = jp ? nativeTextFontLike (font) : font;
    const auto leading = jp ? face.getHeight() * 0.2f : 0.0f;
    int rows = 0;
    for (const auto& part : juce::StringArray::fromLines (shown))
        rows += paragraph (part, font, width, width).lines.size();
    const auto explicitHeight = rows * (face.getHeight() + leading) - leading;
    return int (std::ceil (juce::jmax (explicitHeight, shownWrappedHeight (
        shown, font, width, LabelPolicy::fixed))));
}

struct TightRows
{
    juce::StringArray lines;
    juce::Font face;
    int height() const { return int (std::ceil (lines.size() * face.getHeight())); }
};

inline TightRows tightRows (const juce::String& shown, const juce::Font& face, int width)
{
    TightRows out { {}, requiresJapaneseGlyphs (shown) ? nativeTextFontLike (face) : face };
    if (width > 0)
        for (const auto& part : juce::StringArray::fromLines (shown))
        {
            const auto rows = paragraph (part, face, width, width).lines;
            if (part.isEmpty()) out.lines.add ({});
            else out.lines.addArray (rows);
        }
    return out;
}

// Leave the glyph height unchanged. Only inter-row leading is reclaimed when
// the compact SIGNAL pane shares the available space with its own controls.
inline bool drawTightRows (juce::Graphics& g, const TightRows& rows, juce::Rectangle<int> bounds,
                           juce::Justification alignment)
{
    if (rows.lines.isEmpty() || bounds.isEmpty() || rows.height() > bounds.getHeight()) return false;
    for (const auto& line : rows.lines)
        if (rows.face.getStringWidthFloat (line) > float (bounds.getWidth())) return false;
    juce::Graphics::ScopedSaveState saved (g);
    g.reduceClipRegion (bounds);
    auto y = float (bounds.getY());
    if (alignment.testFlags (juce::Justification::verticallyCentred))
        y += (float (bounds.getHeight()) - rows.height()) * 0.5f;
    for (const auto& line : rows.lines)
    {
        drawMeasured (g, line, juce::Rectangle<float> { float (bounds.getX()), y, float (bounds.getWidth()), rows.face.getHeight() },
                      rows.face, alignment.getOnlyHorizontalFlags() | juce::Justification::verticallyCentred);
        y += rows.face.getHeight();
    }
    return true;
}

inline bool drawIfBalanced (juce::Graphics& g, const juce::String& shown,
                           juce::Rectangle<int> oldRoom, int availableWidth,
                           juce::Justification justification)
{
    if (oldRoom.isEmpty() || shown.isEmpty()) return false;
    const auto font = g.getCurrentFont();
    const auto jp = requiresJapaneseGlyphs (shown);
    const auto face = jp ? nativeTextFontLike (font) : font;
    const float leading = jp ? face.getHeight() * 0.2f : 0.0f;
    const auto step = face.getHeight() + leading;
    auto rows = Plan {};
    for (const auto& p : juce::StringArray::fromLines (shown))
    {
        const auto plan = paragraph (p, font, oldRoom.getWidth(), availableWidth);
        rows.before.addArray (plan.before);
        rows.lines.addArray (plan.lines);
    }
    if (! rows.changed()) return false;

    // Keep the existing band, font, and line spacing. A case whose glyph
    // rows will not fit continues through its exact old renderer.
    const auto height = static_cast<float> (rows.lines.size()) * step - leading;
    if (height > static_cast<float> (oldRoom.getHeight())) return false;
    const auto bounds = oldRoom.withWidth (availableWidth);
    juce::Graphics::ScopedSaveState restore (g);
    g.reduceClipRegion (bounds);
    auto y = static_cast<float> (bounds.getY());
    if (justification.testFlags (juce::Justification::verticallyCentred))
        y += (static_cast<float> (bounds.getHeight()) - height) * 0.5f;
    for (const auto& line : rows.lines)
    {
        drawMeasured (g, line, juce::Rectangle<float> { static_cast<float> (bounds.getX()), y,
                                 static_cast<float> (bounds.getWidth()), face.getHeight() },
                      face, justification.getOnlyHorizontalFlags() | juce::Justification::verticallyCentred);
        y += step;
    }
    return true;
}
}
