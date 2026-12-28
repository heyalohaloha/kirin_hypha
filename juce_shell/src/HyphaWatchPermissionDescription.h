#pragma once

#include "HyphaTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace hypha::watch
{
// Static prose, not a second consent action. Only these two rows use this layout.
class PermissionDescription final : public juce::PopupMenu::CustomComponent
{
public:
    PermissionDescription (juce::String message, presentation::Context context)
        : juce::PopupMenu::CustomComponent (false), text (std::move (message)),
          font (minimumLabelFont (context, typography::TextRole::body, typography::Composition::information)),
          preferredWidth (juce::jlimit (210, 286, context.logicalWidth - 40))
    {
        setTitle (text);
        setDescription (text);
        setInterceptsMouseClicks (false, false);
        setWantsKeyboardFocus (false);
    }

    juce::TextLayout layoutFor (int width) const
    {
        const auto textWidth = static_cast<float> (juce::jmax (1, width - inset * 2));
        juce::TextLayout layout;
        auto requested = font;
        for (int attempt = 0; attempt < 4; ++attempt)
        {
            juce::AttributedString attributed;
            attributed.setWordWrap (juce::AttributedString::WordWrap::byWord);
            attributed.append (text, requested, COL_NORMAL);
            layout.createLayout (attributed, textWidth);
            if (layout.getWidth() > textWidth)
            {
                // A long word or CJK segment can exceed the word-wrap width.
                attributed.setWordWrap (juce::AttributedString::WordWrap::byChar);
                layout.createLayout (attributed, textWidth);
            }
            // CoreText may substitute a face with different metrics. Size to the
            // shaped runs we actually draw, not just the requested primary face.
            auto smallest = requested.getHeight();
            for (int index = 0; index < layout.getNumLines(); ++index)
                for (const auto* run : layout.getLine (index).runs)
                    if (! run->glyphs.isEmpty()) smallest = juce::jmin (smallest, run->font.getHeight());
            if (smallest >= 12.0f || smallest <= 0.0f) break;
            requested = minimumLabelFont (requested, std::ceil (requested.getHeight() * 12.0f / smallest + 0.01f));
        }
        return layout;
    }

    void getIdealSize (int& width, int& height) override
    {
        width = preferredWidth;
        height = juce::roundToInt (std::ceil (layoutFor (width).getHeight())) + verticalMargin * 2;
    }

    void paint (juce::Graphics& g) override
    {
        layoutFor (getWidth()).draw (g, getLocalBounds().reduced (inset, verticalMargin).toFloat());
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }

private:
    static constexpr int inset = 10;
    static constexpr int verticalMargin = 4;
    const juce::String text;
    const juce::Font font;
    const int preferredWidth;
};
}
