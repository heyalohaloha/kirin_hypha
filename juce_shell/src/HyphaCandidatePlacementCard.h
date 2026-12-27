#pragma once

#include "HyphaSelectMenu.h"

// A/B を始める前の 1 枚。置く順を 1 本の線の上に並べ、比べる処理 A・B だけを枠で見せる。
// 字は説明書と同じまま、読み上げの題には順と 2 行の文を全部入れる。
namespace hypha::candidate_compare
{
class PlacementCard final : public juce::PopupMenu::CustomComponent
{
public:
    explicit PlacementCard (const presentation::Context& context)
        : juce::PopupMenu::CustomComponent (false),
          nameFont (minimumLabelFont (labelFont (context, typography::TextRole::sectionTitle,
                                                 typography::Composition::information), 14.0f)),
          lineFont (nativeTextFontLike (minimumLabelFont (labelFont (context, typography::TextRole::unit,
                                                 typography::Composition::information), 14.0f)))
    {
        setTitle (order() + "\n" + text_style::shownText (hardware) + "\n" + text_style::shownText (other));
        setInterceptsMouseClicks (false, false);
        setWantsKeyboardFocus (false);
    }

    static juce::String order() { return juce::String::fromUTF8 (u8"PRE1 → A → PRE2 → B → POST"); }

    void getIdealSize (int& width, int& height) override
    {
        const auto longest = juce::jmax (text_style::shownWidth (lineFont, hardware), text_style::shownWidth (lineFont, other));
        width = juce::jmax (372, juce::roundToInt (std::ceil (longest)) + 2 * inset);
        height = 112;
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced (inset, 10);
        const auto chain = area.removeFromTop (40).toFloat();
        static constexpr const char* names[] { "PRE1", "A", "PRE2", "B", "POST" };
        const auto step = chain.getWidth() / 5.0f;
        const auto centre = [&] (int i) { return chain.getX() + step * ((float) i + 0.5f); };
        g.setColour (select_menu::goldLabel.withAlpha (0.55f));
        g.fillRect (juce::Rectangle<float> (centre (0), chain.getCentreY() - 0.75f, centre (4) - centre (0), 1.5f));
        for (int i = 0; i < 5; ++i)
        {
            const bool device = i == 1 || i == 3;
            const auto node = juce::Rectangle<float> (device ? 36.0f : 54.0f, 28.0f)
                                  .withCentre ({ centre (i), chain.getCentreY() });
            const auto tone = device ? select_menu::ivory : i == 4 ? select_menu::champagne : juce::Colour { 0xffb9ae9f };
            g.setColour (select_menu::window);
            g.fillRect (node.expanded (4.0f, 0.0f)); // 線は名の手前で切る
            if (device)
            {
                g.setColour (tone.withAlpha (0.08f));
                g.fillRoundedRectangle (node, 6.0f);
                g.setColour (tone.withAlpha (0.75f));
                g.drawRoundedRectangle (node.reduced (0.6f), 6.0f, 1.2f);
            }
            g.setColour (tone);
            g.setFont (labelFont (nameFont, nameFont.getHeight()));
            text_style::drawText (g, names[i], node.toNearestInt(), juce::Justification::centred);
            if (i == 4) break;
            const auto next = node.getRight() + 4.0f;
            const auto end = centre (i + 1) - (i % 2 == 0 ? 18.0f : 27.0f) - 4.0f;
            select_menu::paintArrow (g, { (next + end) * 0.5f - 5.0f, node.getY(), 10.0f, node.getHeight() });
        }
        area.removeFromTop (6);
        g.setFont (labelFont (lineFont, lineFont.getHeight()));
        g.setColour (select_menu::ivory);
        text_style::drawText (g, hardware, area.removeFromTop (22), juce::Justification::centred);
        g.setColour (select_menu::ink.withAlpha (0.8f));
        text_style::drawText (g, other, area.removeFromTop (22), juce::Justification::centred);
    }

private:
    static constexpr int inset = 14;
    static constexpr const char* hardware = "One track. Hardware in A or B.";
    static constexpr const char* other = "A different order changes the sound during A/B.";
    juce::Font nameFont, lineFont;
};
}
