#pragma once

#include "../src/HyphaDialog.h"
#include "../src/HyphaNoteDialog.h"
#include "../src/MeasureBackupDialog.h"

#include <cstdlib>
#include <iostream>

// 2026-12-23: every window Hypha asks or tells in is one dark panel with the action in gold.
// For each kind, both languages: above the DAW's window, named for a screen reader, Escape keeps,
// Return never discards, what discards stands apart, and closing the owner while it asks is safe.
namespace hypha::tests
{
// 2026-12-25: a question in a window of its own could sit behind the plug-in's window and stop every
// button unseen. In every size of the picture that can hold it, it asks inside the picture, whole and
// in front; a picture too small for it keeps the window above the DAW.
template <typename Require>
int verifyAskedInside (int kind, const juce::String& name, const Require& require)
{
    int cases = 0;
    for (const auto size : { juce::Point<int> (900, 600), { 600, 400 }, { 450, 300 }, { 300, 200 } })
    {
        juce::Component owner;
        owner.setSize (size.x, size.y);
        juce::Component picture;
        picture.setAlwaysOnTop (true);
        picture.setBounds (owner.getLocalBounds());
        owner.addAndMakeVisible (picture);
        auto window = kind == 0 ? measure_backup_dialog::create (owner)
            : kind == 1 ? dialog::meterReset (owner)
            : kind == 2 ? note_dialog::create (owner, presentation::forEditor (900, 600))
            : kind == 3 ? dialog::info (owner, i18n::tr ("Quick guide: compare PRE and POST"),
                              i18n::tr ("1. Put PRE before the processing and POST after it. Choose that PRE in POST."))
                        : dialog::replaceImage (owner, "Hypha-BLIND-RESULT.png");
        const auto fits = juce::jmin ((float) (size.x - 12) / (float) window->getWidth(),
                                      (float) (size.y - 12) / (float) window->getHeight()) >= dialog::Window::smallest;
        dialog::ask (*window, owner);
        const auto where = name + juce::String (size.x) + "x" + juce::String (size.y);
        require ((window->getParentComponent() == &owner) == fits && window->isOnDesktop() == ! fits,
                 "inside the picture when it fits: " + where);
        require (size.x < 600 || fits, "from 200% every question is inside: " + where);
        if (fits)
        {
            const auto shown = owner.getLocalArea (window.get(), window->getLocalBounds());
            require (owner.getLocalBounds().contains (shown), "whole inside the picture: " + where + " " + shown.toString());
            require (std::abs (shown.getCentreX() - size.x / 2) <= 2 && std::abs (shown.getCentreY() - size.y / 2) <= 2,
                     "in the middle: " + where);
            require (owner.getChildComponent (owner.getNumChildComponents() - 1) == window.get(), "in front of the picture: " + where);
            require (static_cast<juce::Component&> (*window).keyPressed (juce::KeyPress ('3', juce::ModifierKeys::shiftModifier, '#')),
                     "a shortcut does not reach the picture: " + where);
        }
        window.reset();
        require (owner.getNumChildComponents() == 1, "nothing is left on the picture: " + where);
        require (juce::Component::getNumCurrentlyModalComponents() == 0, "nothing stays modal: " + where);
        ++cases;
    }
    return cases;
}
inline bool verifyHyphaDialogs()
{
    const auto require = [] (bool valid, const juce::String& message)
    {
        if (valid) return;
        std::cerr << "Hypha dialog: " << message << '\n';
        std::exit (EXIT_FAILURE);
    };
    const juce::KeyPress escape (juce::KeyPress::escapeKey), enter (juce::KeyPress::returnKey);
    int checked = 0;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        const bool japanese = language == i18n::Language::japanese;
        for (int kind = 0; kind < 5; ++kind)
        {
            auto owner = std::make_unique<juce::Component>();
            owner->setSize (900, 600);
            auto window = kind == 0 ? measure_backup_dialog::create (*owner)
                : kind == 1 ? dialog::meterReset (*owner)
                : kind == 2 ? note_dialog::create (*owner, presentation::forEditor (900, 600))
                : kind == 3 ? dialog::info (*owner, i18n::tr ("Quick guide: compare PRE and POST"),
                                  i18n::tr ("1. Put PRE before the processing and POST after it. Choose that PRE in POST.") + "\n\n"
                                  + i18n::tr ("4. LISTEN and MATCH are for auditioning. Before export, use END or RETURN and confirm POST is back at its normal level."))
                            : dialog::replaceImage (*owner, "Hypha-BLIND-RESULT.png");
            window->setVisible (true);
            // No word is cut across lines, no line is one or two characters, and a numbered list is set left.
            if (auto* own = dynamic_cast<dialog::Window*> (window.get()))
            {
                const auto& shown = own->shownWords();
                require (window->getLocalBounds().contains (shown.getBounds()), "the words are inside the window");
                for (const auto& line : shown.shownLines())
                {
                    require (line.text.isEmpty() || line.text.length() > 2, "no stranded characters: " + line.text);
                    if (kind == 1) std::cout << "DIALOGLINE " << line.text << '\n';
                }
                require (shown.isList() == (kind == 3), "only the numbered guide is set left");
            }
            const auto name = juce::String (kind) + (japanese ? " ja " : " en ");
            require (window->isAlwaysOnTop(), name + "stays above the DAW's window");
            require (window->getName().isNotEmpty() && window->getDescription().isNotEmpty(),
                     name + "a screen reader gets the title and the words");
            int gold = 0, escapes = 0, keptRight = 0, discardLeft = window->getWidth();
            for (int i = 0; i < window->getNumButtons(); ++i)
            {
                auto* button = dynamic_cast<juce::TextButton*> (window->getButton (i));
                require (button != nullptr && button->getTitle().isNotEmpty(), name + "every button is named");
                const auto label = button->getButtonText();
                const auto where = name + label + " " + button->getBounds().toString() + " in " + window->getLocalBounds().toString();
                require (window->getLocalBounds().contains (button->getBounds())
                             && window->getComponentAt (button->getBounds().getCentre()) == button, "inside and reachable: " + where);
                require (text_style::shownWidth (button->getLookAndFeel().getAlertWindowFont().withHeight (15.0f), label)
                             <= (float) button->getWidth() - 8.0f, "the whole label: " + where);
                for (int other = 0; other < window->getNumChildComponents(); ++other)
                {
                    auto* child = window->getChildComponent (other);
                    const bool control = dynamic_cast<juce::TextButton*> (child) != nullptr
                                      || dynamic_cast<juce::TextEditor*> (child) != nullptr;
                    require (child == button || ! control || ! child->getBounds().intersects (button->getBounds()),
                             "nothing overlaps: " + where);
                }
                const auto is = dialog::kindOf (*button);
                gold += is == dialog::Kind::primary ? 1 : 0;
                escapes += button->isRegisteredForShortcut (escape) ? 1 : 0;
                if (is == dialog::Kind::discard)
                {
                    discardLeft = juce::jmin (discardLeft, button->getX());
                    require (! button->isRegisteredForShortcut (enter) && ! button->isRegisteredForShortcut (escape),
                             "no key discards: " + where);
                }
                else keptRight = juce::jmax (keptRight, button->getRight());
            }
            require (gold == (kind == 1 || kind == 4 ? 0 : 1), name + "one gold action, none where the answer discards");
            require (escapes == 1, name + "Escape answers the one that keeps");
            if (discardLeft < window->getWidth())
                require (discardLeft - keptRight >= dialog::Window::apart, name + "what discards stands apart");
            // The owner goes away while the window asks: the window closes with it.
            window->enterModalState (false, juce::ModalCallbackFunction::create ([] (int) {}), false);
            owner.reset();
            window.reset();
            require (juce::Component::getNumCurrentlyModalComponents() == 0, name + "nothing stays modal");
            checked += verifyAskedInside (kind, name, require);
            ++checked;
        }
    }
    std::cout << "Hypha dialogs: " << checked << " kind/language cases are one panel, named, keyed and safe to close\n";
    return true;
}
}
