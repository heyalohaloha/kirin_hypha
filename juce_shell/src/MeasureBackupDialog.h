#pragma once

#include "HyphaDialog.h"

// The window for a measurement backup left by an earlier session. Save is the action; Discard stands
// apart and the message says what it removes.
namespace hypha::measure_backup_dialog
{
inline std::unique_ptr<juce::AlertWindow> create (juce::Component& owner)
{
    using i18n::tr;
    auto window = std::make_unique<dialog::Window> (tr ("A previous measurement is available"),
        tr ("Discard backup removes only the previous measurement kept on this computer, not files you saved."), &owner);
    window->add (tr ("Save a copy"), 1, dialog::Kind::primary, juce::KeyPress (juce::KeyPress::returnKey));
    window->add (tr ("Later"), 0, dialog::Kind::plain, juce::KeyPress (juce::KeyPress::escapeKey));
    window->add (tr ("Discard backup"), 2, dialog::Kind::discard);
    dialog::centre (*window, owner);
    return window;
}
}
