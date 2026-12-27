#pragma once
#include "HyphaLanguage.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace hypha::reference_ui
{
inline juce::PopupMenu compareMenuItems (const juce::String& chosen, bool mayRematch, bool mayChoose)
{
    juce::PopupMenu items;
    if (chosen.isNotEmpty())
    {
        items.addItem (3, chosen, false, true);
        items.addSeparator();
    }
    // Show the distinct action, but never offer a match from missing or old input.
    if (! mayRematch || ! mayChoose) items.addSectionHeader (hypha::i18n::tr ("Follow the comparison status first."));
    items.addItem (4, hypha::i18n::tr ("Match levels"), mayRematch);
    items.addItem (1, hypha::i18n::tr ("Choose another app"), mayChoose);
    items.addItem (2, hypha::i18n::tr ("End comparison (return to DAW)"));
    return items;
}
}
