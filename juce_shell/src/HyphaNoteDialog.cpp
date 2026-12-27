#include "HyphaNoteDialog.h"

#include "HyphaLanguage.h"

namespace hypha::note_dialog
{
std::unique_ptr<juce::AlertWindow> create (juce::Component& owner, const presentation::Context& context)
{
    // Built in the language shown; a note may be typed in Japanese, which the native font carries.
    auto window = std::make_unique<dialog::Window> ("NOTE", i18n::tr ("Attach a note to the current sample position."), &owner);
    window->addTextEditor ("memo", {}, "NOTE");
    if (auto* editor = window->getTextEditor ("memo"))
    {
        editor->setInputRestrictions (240);
        editor->setFont (nativeTextFont (context, typography::TextRole::body));
    }
    window->add ("ADD", 1, dialog::Kind::primary, juce::KeyPress (juce::KeyPress::returnKey));
    window->add ("CANCEL", 0, dialog::Kind::plain, juce::KeyPress (juce::KeyPress::escapeKey));
    // Centre it at the size JUCE laid it out for (title, text, memo and buttons).
    dialog::centre (*window, owner);
    return window;
}
}
