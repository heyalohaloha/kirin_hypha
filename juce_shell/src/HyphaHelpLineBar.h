#pragma once

#include <cmath>
#include <utility>

#include <juce_gui_basics/juce_gui_basics.h>

#include "HyphaLanguage.h"
#include "HyphaLevelMetricContract.h"
#include "HyphaObservatoryContract.h"
#include "HyphaPresentationContext.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

// At 300% and above graph help grows up from the top of the footer.
// Footer controls use the status at the left. Both let the pointer through.
namespace hypha
{
namespace help_line
{
inline juce::Rectangle<int> aboveFooter (juce::Rectangle<int> area, juce::Rectangle<int> footer)
{
    return area.withBottomY (footer.getY());
}
inline bool validIntegratedBreak (const juce::String& whole, const juce::StringArray& lines)
{
    static const auto stop = juce::String::fromUTF8 (u8"。");
    if (lines.size() != 2 || lines[1].isEmpty() || lines[0] + lines[1] != whole) return false;
    // The first complete clause is the only allowed line break for this help.
    return lines[0].length() == whole.indexOf (stop) + 1 && lines[0].endsWith (stop);
}

inline juce::StringArray integratedFootnoteLines (const juce::Font& font,
                                                 const juce::String& help, float width)
{
    if (i18n::current() != i18n::Language::japanese || width <= 0.0f) return {};
    bool known = false;
    for (const auto* side : { "POST. ", "PRE. ", "POST minus PRE. " })
        known |= help == juce::String (side) + level_metrics::scopeHelp (level_metrics::Metric::integrated);
    if (! known || text_style::shownWidth (font, help) <= width) return {};
    const auto whole = text_style::shownText (help);
    const auto stop = whole.indexOf (juce::String::fromUTF8 (u8"。"));
    if (stop <= 0) return {};
    juce::StringArray lines { whole.substring (0, stop + 1), whole.substring (stop + 1) };
    if (! validIntegratedBreak (whole, lines)) return {};
    for (const auto& line : lines)
        if (text_style::shownWidth (font, line, text_style::LabelPolicy::fixed) > width) return {};
    return lines;
}
// Every word of `help`, in as many lines as `width` needs: nothing is cut with an ellipsis and no
// letter is squeezed. Empty when one line holds it. Japanese breaks between phrases, never before a
// closing mark (HyphaTextStyle.cpp); English breaks at spaces.
inline juce::StringArray wrappedLines (const juce::Font& font, const juce::String& help, float width)
{
    const auto shown = text_style::shownText (help).replaceCharacters ("\r\n", "  ");
    const auto measure = [&font] (const juce::String& line)
    { return text_style::shownWidth (font, line, text_style::LabelPolicy::fixed); };
    if (width <= 0.0f || measure (shown) <= width) return {};
    if (auto clause = integratedFootnoteLines (font, help, width); ! clause.isEmpty()) return clause;
    if (requiresJapaneseGlyphs (shown))
        return text_style::japaneseLines (shown, nativeTextFontLike (font), width);
    juce::StringArray words, lines;
    words.addTokens (shown, " ", {});
    juce::String line;
    for (const auto& word : words)
    {
        const auto next = line.isEmpty() ? word : line + " " + word;
        if (line.isNotEmpty() && measure (next) > width)
        {
            lines.add (line.trimEnd());
            line = word;
        }
        else
            line = next;
        // One word wider than the line itself (a long name): it goes on in the next line.
        while (line.length() > 1 && measure (line) > width)
        {
            auto length = line.length() - 1;
            while (length > 1 && measure (line.substring (0, length)) > width) --length;
            lines.add (line.substring (0, length));
            line = line.substring (length);
        }
    }
    if (line.trim().isNotEmpty()) lines.add (line.trimEnd());
    return lines;
}
}

class HelpLineBar final : public juce::Component
{
public:
    HelpLineBar()
    {
        setComponentID ("help-line");
        setInterceptsMouseClicks (false, false);
        setAlwaysOnTop (true);
    }

    // A fault card on screen (parent coordinates, empty without one). Help that would touch it
    // stands on its top edge instead, so its words, code and Close stay readable.
    juce::Rectangle<int> keepClear;

    // `freeRow`: a taller footer whose own row above the controls says nothing to read now. The help takes
    // that row first, so the settings that stand just above the footer stay in view.
    void showAboveControls (const juce::String& english, juce::Rectangle<int> footer, int menuStart,
                            presentation::Context next, const juce::String& keyMark, bool freeRow = false)
    {
        const auto height = observatory::footerHeight (next.density);
        const auto row = footer.withRight (juce::jmin (footer.getRight(), menuStart)).withHeight (height);
        const auto controls = freeRow && footer.getHeight() > height ? footer.withTop (footer.getBottom() - height) : footer;
        show (english, help_line::aboveFooter (row.withHeight (juce::jmax (height, controls.getY() - footer.getY())), controls),
              footer, next, keyMark);
    }

    // `area`: the help row; `footer`: the footer row's panel. Both in the
    // parent's coordinates. `mark`: the key of what is pointed at, at the right; the text gives way to
    // it, so the key is never the part cut off. Nothing to show hides it. `beside`: the footer's own
    // notice row over MENU and size. It is covered too, so no tail of a longer notice stays there.
    void show (const juce::String& english, juce::Rectangle<int> area, juce::Rectangle<int> footer,
               presentation::Context next, const juce::String& keyMark = {},
               juce::Rectangle<int> beside = {})
    {
        const auto font = labelFont (next, typography::TextRole::unit, typography::Composition::information);
        const auto width = area.getWidth() - 16 - markWidth (font, keyMark);
        auto wrapped = help_line::wrappedLines (font, english, float (width));
        const auto height = juce::jmax (area.getHeight(), wrapped.size() * linePitch (font) + 4);
        if (area.withTop (area.getBottom() - height).intersects (keepClear))
        {
            area.setY (keepClear.getY() - area.getHeight());
            beside = {}; // the footer's notice row stays under the card
        }
        if (! wrapped.isEmpty())
        {
            if (area.getBottom() >= height) area.setTop (area.getBottom() - height);
            else wrapped.clear();
        }
        const auto whole = beside.isEmpty() ? area : area.getUnion (beside);
        const bool changed = english != text || keyMark != mark || area != rail || whole != getBounds() || beside != tail
            || footer != footerPanel || ! (next == context) || wrapped != lines;
        lines = std::move (wrapped);
        text = english;
        mark = keyMark;
        footerPanel = footer;
        context = next;
        rail = area;
        tail = beside;
        setBounds (whole);
        setVisible ((text.isNotEmpty() || mark.isNotEmpty()) && ! area.isEmpty());
        if (changed) repaint();
    }

    static juce::Colour textColour() noexcept { return COL_NORMAL; }

    const juce::String& shownText() const noexcept { return text; }
    const juce::String& shownMark() const noexcept { return mark; }

    void paint (juce::Graphics& g) override
    {
        juce::RectangleList<int> covered (rail - getPosition());
        if (! tail.isEmpty()) covered.add (tail - getPosition()); // never MENU nor size below it
        g.reduceClipRegion (covered);
        g.fillAll (BG);
        const auto panel = rail.getBottom() <= footerPanel.getY() ? rail
                         : lines.isEmpty() ? footerPanel : footerPanel.withTop (rail.getY());
        surface_material::paintPanel (g, (panel - getPosition()).toFloat(), 0.76f, 4.0f);
        g.setColour (textColour());
        g.setFont (labelFont (context, typography::TextRole::unit, typography::Composition::information));
        auto row = (rail - getPosition()).reduced (8, 0);
        if (mark.isNotEmpty())
        {
            const auto width = markWidth (g.getCurrentFont(), mark) - 12;
            g.setColour (COL_FLORA_BR);
            text_style::drawText (g, mark, row.removeFromRight (juce::jmin (width, row.getWidth())),
                                  juce::Justification::centredRight, false);
            row.removeFromRight (12);
            g.setColour (textColour());
        }
        if (lines.isEmpty())
        {
            text_style::drawEllipsized (g, text, row, juce::Justification::centredLeft);
            return;
        }
        const auto pitch = linePitch (g.getCurrentFont());
        // The lines were measured in the font of the whole help; one without Japanese keeps it.
        if (requiresJapaneseGlyphs (text_style::shownText (text)))
            g.setFont (nativeTextFontLike (g.getCurrentFont()));
        row.removeFromTop (juce::jmax (0, (row.getHeight() - lines.size() * pitch) / 2));
        for (const auto& line : lines)
            text_style::drawText (g, line, row.removeFromTop (pitch).toFloat(),
                juce::Justification::centredLeft, false, text_style::LabelPolicy::fixed);
    }

private:
    static int markWidth (const juce::Font& font, const juce::String& value)
    {
        return value.isEmpty() ? 0
            : static_cast<int> (std::ceil (text_style::shownWidth (font, value))) + 14;
    }
    static int linePitch (const juce::Font& font)
    {
        return static_cast<int> (std::ceil (font.getHeight() * 1.2f));
    }

    juce::String text, mark;
    juce::StringArray lines;
    juce::Rectangle<int> footerPanel, rail, tail; // parent coordinates
    presentation::Context context = presentation::defaultContext();
};
}
