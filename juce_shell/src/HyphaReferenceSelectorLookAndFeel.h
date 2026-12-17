#pragma once

#include "HyphaSurfaceMaterial.h"
#include "HyphaLanguage.h"
#include "HyphaTextLookAndFeel.h"
#include "HyphaTheme.h"
#include <cmath>

namespace hypha::reference_ui
{
class ReferenceSelectorLookAndFeel final : public TextLookAndFeel
{
public:
    inline static const juce::Identifier captionProperty { "reference-picker-caption" };
    inline static const juce::Identifier chartValueProperty { "reference-picker-chart-value" };
    void setPresentationContext (presentation::Context next) noexcept { context = next; }

    void drawLabel (juce::Graphics& g, juce::Label& label) override
    {
        const auto* box = dynamic_cast<const juce::ComboBox*> (label.getParentComponent());
        if (box == nullptr || ! static_cast<bool> (box->getProperties()[chartValueProperty]) || label.isBeingEdited())
        {
            if (songSelector (box)) drawLabelWithPolicy (g, label, text_style::LabelPolicy::fixed);
            else TextLookAndFeel::drawLabel (g, label);
            return;
        }
        // Both chart-first picker values use the same font; shorten the value, never the glyphs.
        g.setColour (label.findColour (juce::Label::textColourId).withMultipliedAlpha (label.isEnabled() ? 1.0f : 0.5f));
        g.setFont (minimumLabelFont (nativeTextFont (context, typography::TextRole::readout, typography::Composition::information), 12.0f, true));
        const auto area = getLabelBorderSize (label).subtractedFrom (label.getLocalBounds()).toFloat();
        text_style::drawText (g, label.getText(), area, label.getJustificationType(),
                              true, text_style::LabelPolicy::fixed);
    }

    void drawPopupMenuItemWithOptions (juce::Graphics& g, const juce::Rectangle<int>& area, bool highlighted,
                                       const juce::PopupMenu::Item& item, const juce::PopupMenu::Options& options) override
    {
        if (! songSelector (options.getTargetComponent()))
            return TextLookAndFeel::drawPopupMenuItemWithOptions (g, area, highlighted, item, options);
        const select_menu::Row row { item.isSeparator, item.isEnabled, highlighted, item.isTicked, false,
                                     item.text, item.shortcutKeyDescription, item.colour != juce::Colour() ? &item.colour : nullptr };
        select_menu::paintRow (g, area, row, getPopupMenuFont(), text_style::LabelPolicy::fixed);
    }

    void getIdealPopupMenuItemSizeWithOptions (const juce::String& text, bool separator, int height,
                                               int& idealWidth, int& idealHeight,
                                               const juce::PopupMenu::Options& options) override
    {
        if (! songSelector (options.getTargetComponent()))
            return TextLookAndFeel::getIdealPopupMenuItemSizeWithOptions (text, separator, height, idealWidth, idealHeight, options);
        select_menu::idealRowSize (text_style::shownText (text, text_style::LabelPolicy::fixed), separator, height,
                                   getPopupMenuFont(), idealWidth, idealHeight);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        const key_light::Scope light (button);
        surface_material::paintControl (g, button.getLocalBounds().toFloat().reduced (0.5f),
            highlighted && button.isEnabled(), down && button.isEnabled(), button.getToggleState(),
            button.findColour (juce::TextButton::textColourOffId));
    }

    static constexpr auto inlinePrefix = "reference-inline-prefix";
    int prefixWidth (juce::ComboBox& box)
    {
        const auto text = box.getProperties().getWithDefault (inlinePrefix, {}).toString();
        if (text.isEmpty()) return 0;
        const auto font = displayTextFont (text, context, typography::TextRole::unit, typography::Composition::information);
        return juce::jmax (0, juce::jmin (box.getWidth() - 46, juce::roundToInt (std::ceil (font.getStringWidthFloat (text))) + 7));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        TextLookAndFeel::positionComboBoxText (box, label);
        label.setBounds (label.getBounds().withTrimmedLeft (box.getProperties()[captionProperty].toString().isNotEmpty()
            ? captionWidth : prefixWidth (box)));
    }

    void drawComboBox (juce::Graphics& g,
                       int width,
                       int height,
                       bool isButtonDown,
                       int,
                       int,
                       int,
                       int,
                       juce::ComboBox& box) override
    {
        const auto area = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height)
                              .reduced (0.5f);
        const key_light::Scope light (box);
        const bool pressed = isButtonDown && box.isEnabled();
        surface_material::paintControl (
            g, area, box.isMouseOver() && box.isEnabled(), pressed, false, COL_FLORA_BR);

        if (const auto width = prefixWidth (box); width > 0)
        {
            const auto text = box.getProperties().getWithDefault (inlinePrefix, {}).toString();
            g.setFont (displayTextFont (text, context, typography::TextRole::unit, typography::Composition::information));
            g.setColour (COL_TEXT_TERTIARY);
            text_style::drawText (g, text, area.toNearestInt().withTrimmedLeft (6).withWidth (width - juce::jmin (width, 3)).toFloat(),
                                  juce::Justification::centredLeft, false, text_style::LabelPolicy::fixed);
        }
        const auto centreY = area.getCentreY() + (pressed ? 1.0f : 0.0f);
        const auto right = area.getRight() - 9.0f;
        g.setColour (box.findColour (juce::ComboBox::arrowColourId)
                         .withAlpha (box.isEnabled() ? 0.88f : 0.28f));
        surface_material::strokeMenuArrow (g, { right - 3.0f, centreY + 1.5f }, 3.0f, 3.5f, 1.1f);
        auto caption = box.getProperties()[captionProperty].toString();
        if (caption.isEmpty()) return;
        if (i18n::current() == i18n::Language::japanese)
            caption = juce::String::fromUTF8 (caption == "SET" ? u8"セット" : u8"曲");
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (minimumLabelFont (displayTextFont (caption, context, typography::TextRole::unit,
                                   typography::Composition::information), 12.0f, true));
        text_style::drawEllipsized (g, caption, { 5, 0, captionWidth, height }, juce::Justification::centredLeft);
    }

    juce::Font getComboBoxFont (juce::ComboBox& box) override
    {
        return displayTextFont (box.getText(), context, typography::TextRole::readout,
                                typography::Composition::information);
    }

    juce::Font getPopupMenuFont() override
    {
        return nativeTextFont (presentation::forOutput (
            context.logicalWidth, context.logicalHeight,
            presentation::OutputTarget::popup), typography::TextRole::menu);
    }

private:
    static bool songSelector (const juce::Component* component)
    {
        return component != nullptr && (component->getComponentID() == "reference-song"
                                        || component->getComponentID() == "reference-check-song");
    }

    static constexpr int captionWidth = 38;
    presentation::Context context = presentation::defaultContext();
};
}
