#pragma once
#include "../HyphaTextLookAndFeel.h"

namespace hypha::app_compare
{
class AppPickerLookAndFeel final : public TextLookAndFeel
{
public:
    juce::Font getPopupMenuFont() override
    {
        return minimumLabelFont (nativeTextFont (presentation::forOutput (450, 300, presentation::OutputTarget::popup),
                                                 typography::TextRole::menu), 18.0f);
    }
    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool separator,
                            bool active, bool highlighted, bool ticked, bool submenu,
                            const juce::String& text, const juce::String& shortcut,
                            const juce::Drawable* icon, const juce::Colour* colour) override
    {
        select_menu::Row row;
        row.separator=separator; row.active=active; row.pointed=highlighted;
        row.chosen=ticked; row.submenu=submenu; row.text=text; row.shortcut=shortcut; row.colour=colour;
        // App names are external strings; leave them alone. The call site already
        // localizes Cancel and the session hint, and JUCE keeps its menu AX/keyboard.
        row.icon = icon;
        if (colour == nullptr) row.colour = &select_menu::ivory;
        select_menu::paintRow (g, area, row, getPopupMenuFont(), text_style::LabelPolicy::fixed);
    }
    void getIdealPopupMenuItemSize (const juce::String& text, bool separator, int height,
                                    int& idealWidth, int& idealHeight) override
    {
        select_menu::idealRowSize (text, separator, height, getPopupMenuFont(), idealWidth, idealHeight);
        if (! separator) { idealWidth += select_menu::appIconSlot; idealHeight = juce::jmax (38, idealHeight); }
    }
};
inline AppPickerLookAndFeel& appPickerAppearance()
{
    static AppPickerLookAndFeel look;
    return look;
}
}
