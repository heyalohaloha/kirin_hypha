#pragma once

#include "HyphaTextLookAndFeel.h"
#include "HyphaUiContract.h"

namespace hypha::kirin_popup
{
class LookAndFeel final : public TextLookAndFeel
{
public:
    explicit LookAndFeel (bool opaqueBackground = false)
    {
        if (opaqueBackground)
            setColour (juce::PopupMenu::backgroundColourId, select_menu::window.withAlpha (1.0f));
    }

    juce::Font getPopupMenuFont() override
    {
        return nativeTextFont (presentation::forOutput (450, 300, presentation::OutputTarget::popup),
                               typography::TextRole::menu);
    }
};

inline LookAndFeel& appearance()
{
    static LookAndFeel lookAndFeel;
    return lookAndFeel;
}

// Separate static object: never change the shared appearance of other open popups.
inline LookAndFeel& opaqueAppearance()
{
    static LookAndFeel lookAndFeel (true);
    return lookAndFeel;
}

inline juce::PopupMenu::Options options (juce::Component& anchor, juce::Component& lifetime, int width)
{
    return juce::PopupMenu::Options().withTargetComponent (&anchor).withDeletionCheck (lifetime)
        .withMinimumWidth (juce::jlimit (300, 420, width)).withMaximumNumColumns (1)
        .withStandardItemHeight (ui_contract::pairMenuItemHeight);
}
}
