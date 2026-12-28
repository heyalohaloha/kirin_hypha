#pragma once

#include "HyphaMiddleEllipsis.h"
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
    inline static const juce::Identifier nameAloneProperty { "reference-picker-name-alone" }; // for "nothing selected", when the whole of it does not fit
    void setPresentationContext (presentation::Context next) noexcept { context = next; }

    void drawLabel (juce::Graphics& g, juce::Label& label) override
    {
        auto* box = dynamic_cast<juce::ComboBox*> (label.getParentComponent());
        if (box == nullptr || label.isBeingEdited())
            return TextLookAndFeel::drawLabel (g, label);
        drawValue (g, *box, label, label.getText());
    }

    // B's chosen target is not one of the songs in the list, so its name arrives as the text for "nothing
    // selected". It stands where a song's name stands: after the caption, in the same ink.
    void drawComboBoxTextWhenNothingSelected (juce::Graphics& g, juce::ComboBox& box, juce::Label& label) override
    {
        if (! songSelector (&box)) return TextLookAndFeel::drawComboBoxTextWhenNothingSelected (g, box, label);
        juce::Graphics::ScopedSaveState state (g);
        g.setOrigin (label.getPosition());
        g.reduceClipRegion (label.getLocalBounds());
        drawValue (g, box, label, box.getTextWhenNothingSelected(), box.getProperties()[nameAloneProperty].toString());
    }

    void drawValue (juce::Graphics& g, juce::ComboBox& box, juce::Label& label, juce::String text, const juce::String& nameAlone = {})
    {
        // Keep all closed REFERENCE picker values at the measured 15 px floor.
        // Names are not localized; labels that contain UI copy still may be.
        const bool chart = static_cast<bool> (box.getProperties()[chartValueProperty]);
        const auto policy = chart || songSelector (&box) ? text_style::LabelPolicy::fixed
                                                        : text_style::LabelPolicy::localized;
        g.fillAll (label.findColour (juce::Label::backgroundColourId));
        // The one song or set there is stays as bright as any other: grey would read as "not available".
        g.setColour (label.findColour (juce::Label::textColourId).withMultipliedAlpha (label.isEnabled() || onlyChoice (box) ? 1.0f : 0.5f));
        g.setFont (chart ? minimumLabelFont (nativeTextFont (context, typography::TextRole::readout,
                                       typography::Composition::information), 15.f) : getComboBoxFont (box));
        auto area = getLabelBorderSize (label).subtractedFrom (label.getLocalBounds()).toFloat();
        // 曲とセットの名は真ん中を省く（後ろの版や番号を残す）。右の矢印の場所は欄の外にあるので、欄の右端まで使う。
        const bool named = songSelector (&box) || chart;
        if (named) area.setRight (static_cast<float> (label.getWidth()));
        if (nameAlone.isNotEmpty() && text_style::shownWidth (g.getCurrentFont(), text, text_style::LabelPolicy::fixed) > area.getWidth()) text = nameAlone;
        const auto value = named
            ? text_style::titleBeforeState (text, g.getCurrentFont(), area.getWidth(),
                                            ! text.endsWith ("   " + i18n::tr ("PREPARING"))) : text;
        text_style::drawText (g, value, area, label.getJustificationType(), true, policy);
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
    int naturalPrefixWidth (juce::ComboBox& box)
    {
        const auto text = box.getProperties().getWithDefault (inlinePrefix, {}).toString();
        if (text.isEmpty()) return 0;
        const auto font = minimumLabelFont (displayTextFont (text, context, typography::TextRole::unit, typography::Composition::information), prefixFloor());
        return juce::roundToInt (std::ceil (font.getStringWidthFloat (text))) + 7;
    }

    int valueWidthWithChrome (juce::ComboBox& box)
    {
        const auto caption = box.getProperties()[captionProperty].toString().isNotEmpty()
            ? captionSpan (box) : naturalPrefixWidth (box);
        return caption + valueChrome + juce::roundToInt (std::ceil (text_style::shownWidth (
            getComboBoxFont (box), box.getText(), text_style::LabelPolicy::fixed)));
    }

    // The name starts where its own caption ends: the one letter of the Japanese song caption does not cost it four.
    int captionSpan (const juce::ComboBox& box)
    {
        const auto caption = shownCaption (box);
        return juce::jlimit (18, captionWidth, juce::roundToInt (std::ceil (text_style::shownWidth (
            minimumLabelFont (captionFont (caption), 15.0f), caption, text_style::LabelPolicy::fixed))) + 8);
    }

    int prefixWidth (juce::ComboBox& box)
    {
        return juce::jmax (0, juce::jmin (box.getWidth() - 46, naturalPrefixWidth (box)));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        TextLookAndFeel::positionComboBoxText (box, label);
        const auto prefix = box.getProperties()[captionProperty].toString().isNotEmpty()
            ? captionSpan (box) : prefixWidth (box);
        if (largeCheckPicker())
        {
            // Keep one shared horizontal contract for fitting and drawing; the arrow's space is untouched.
            const auto left = valueLeft + prefix;
            label.setBounds (label.getBounds().withX (left)
                .withWidth (juce::jmax (0, box.getWidth() - left - valueRight)));
        }
        else label.setBounds (label.getBounds().withTrimmedLeft (prefix));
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
            g.setFont (minimumLabelFont (displayTextFont (text, context, typography::TextRole::unit, typography::Composition::information), prefixFloor()));
            g.setColour (COL_TEXT_SECONDARY);
            text_style::drawText (g, text, area.toNearestInt().withTrimmedLeft (6).withWidth (width - juce::jmin (width, 3)).toFloat(),
                                  juce::Justification::centredLeft, false, text_style::LabelPolicy::fixed);
        }
        const auto centreY = area.getCentreY() + (pressed ? 1.0f : 0.0f);
        const auto right = area.getRight() - 9.0f;
        g.setColour (box.findColour (juce::ComboBox::arrowColourId)
                         .withAlpha (box.isEnabled() ? 0.88f : 0.28f));
        if (! onlyChoice (box)) surface_material::strokeMenuArrow (g, { right - 3.0f, centreY + 1.5f }, 3.0f, 3.5f, 1.1f);
        const auto caption = shownCaption (box);
        if (caption.isEmpty()) return;
        g.setColour (COL_TEXT_SECONDARY);
        g.setFont (minimumLabelFont (captionFont (caption), 15.0f));
        text_style::drawEllipsized (g, caption, { 5, 0, captionWidth, height }, juce::Justification::centredLeft);
    }

    juce::Font getComboBoxFont (juce::ComboBox& box) override
    {
        return minimumLabelFont (displayTextFont (box.getText(), context, typography::TextRole::readout,
                                typography::Composition::information), largeCheckPicker() ? 25.f : 15.f);
    }

    juce::Font getPopupMenuFont() override
    {
        return nativeTextFont (presentation::forOutput (
            context.logicalWidth, context.logicalHeight,
            presentation::OutputTarget::popup), typography::TextRole::menu);
    }

private:
    bool largeCheckPicker() const noexcept { return context.referenceCheck && context.logicalWidth >= 1000; }
    float prefixFloor() const noexcept { return largeCheckPicker() ? 20.f : 15.f; }

    static bool songSelector (const juce::Component* component)
    {
        return component != nullptr && (component->getComponentID() == "reference-song"
                                        || component->getComponentID() == "reference-check-song");
    }

    // A song or a set that is the only one: there is nothing to open, and its name is the answer.
    static bool onlyChoice (const juce::ComboBox& box)
    {
        return ! box.isEnabled() && box.getNumItems() == 1 && box.getSelectedId() != 0
            && (songSelector (&box) || box.getComponentID() == "reference-song-set");
    }
    static juce::String shownCaption (const juce::ComboBox& box)
    {
        const auto caption = box.getProperties()[captionProperty].toString();
        return caption.isEmpty() || i18n::current() != i18n::Language::japanese ? caption
            : juce::String::fromUTF8 (caption == "SET" ? u8"セット" : u8"曲");
    }
    juce::Font captionFont (const juce::String& caption)
    {
        return displayTextFont (caption, context, typography::TextRole::unit, typography::Composition::information);
    }

    static constexpr int valueLeft = 4, valueRight = 23, valueChrome = valueLeft + valueRight + 7;
    static constexpr int captionWidth = 46;
    presentation::Context context = presentation::defaultContext();
};
}
