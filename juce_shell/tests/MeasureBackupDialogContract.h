#pragma once

#include "../src/HyphaUiContract.h"
#include "HyphaDialogContract.h"
#include "../src/MeasureBackupDialog.h"

#include <cstdlib>
#include <iostream>

// 2026-12-23: in REAPER on macOS this window drew its Japanese buttons with JUCE's default
// LookAndFeel, as Latin and currency signs. Each label is drawn by the font that carries it.
namespace hypha::tests
{
inline void verifyMeasureBackupDialog()
{
    const auto require = [] (bool valid, const juce::String& message)
    {
        if (valid) return;
        std::cerr << "Measurement backup dialog: " << message << '\n';
        std::exit (EXIT_FAILURE);
    };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        const bool japanese = language == i18n::Language::japanese;
        juce::Component owner;
        owner.setSize (900, 600);
        auto dialog = measure_backup_dialog::create (owner);
        require (dialog->getNumButtons() == 3, "save, discard and later");
        dialog->setVisible (true);
        for (int index = 0; index < dialog->getNumButtons(); ++index)
        {
            auto* button = dynamic_cast<juce::TextButton*> (dialog->getButton (index));
            require (button != nullptr && dynamic_cast<dialog::LookAndFeel*> (&button->getLookAndFeel()) != nullptr, "a button of Hypha's dialog style");
            const auto label = button->getButtonText();
            require (requiresJapaneseGlyphs (label) == japanese, "every button is in the language shown: " + label);
            const auto font = button->getLookAndFeel().getAlertWindowFont().withHeight (15.0f);
            require ((japanese ? nativeTextFontLike (font) : font).getStringWidth (label) <= button->getWidth()
                         && dialog->getLocalBounds().contains (button->getBounds())
                         && dialog->getComponentAt (button->getBounds().getCentre()) == button,
                     "the whole label and button are inside the window: " + label);
        }
        require (dialog->getButton (1)->isRegisteredForShortcut (juce::KeyPress (juce::KeyPress::escapeKey)),
                 "Escape answers Later, which keeps the backup");
    }
    std::cout << "Measurement backup dialog: three readable buttons in both languages\n";
}
}
