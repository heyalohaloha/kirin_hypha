#pragma once

#include "../src/HyphaBlindImageSheet.h"
#include "../src/HyphaNameTextEditor.h"
#include <stdexcept>

namespace hypha::tests
{
inline void verifyBlindImageNameEditing()
{
    blind_image::Sheet sheet ("test");
    blind_image::Facts facts;
    facts.nameA = "PRE";
    facts.nameB = "POST";
    sheet.open (facts);
    for (const bool second : { false, true })
    {
        auto& field = sheet.nameField (second);
        auto& component = static_cast<juce::Component&> (field);
        for (const auto cause : { juce::Component::focusChangedByTabKey, juce::Component::focusChangedByMouseClick,
                                  juce::Component::focusChangedDirectly })
        {
            field.setText (second ? "POST" : "PRE", false);
            component.focusGained (cause);
            if (field.getHighlightedRegion() != juce::Range<int> (0, field.getText().length()))
                throw std::runtime_error ("focus must select the whole image name");
            field.insertTextAtCaret ("New");
            if (field.getText() != "New") throw std::runtime_error ("typing must replace the focused name");
        }
        // Windows hosts may consume WM_KEYDOWN before the name receives the character.
        // Check the installed editor type as well as the platform-neutral decision model.
        auto* preCharacterOwner = dynamic_cast<hypha::NameTextEditor*> (&field);
        if (preCharacterOwner == nullptr)
            throw std::runtime_error ("SAVE IMAGE name must own Windows pre-character select-all");
        const auto ctrl = juce::ModifierKeys (juce::ModifierKeys::ctrlModifier);
        field.setText ("Longer name", false);
        field.setCaretPosition (3);
        if (hypha::consumeNameSelectAll (field, true, false, ctrl, true)
            || hypha::consumeNameSelectAll (field, true, true, {}, true))
            throw std::runtime_error ("unfocused or unmodified select-all stays outside the image name");
        if (!hypha::consumeNameSelectAll (field, true, true, ctrl, true))
            throw std::runtime_error ("focused name takes select-all before host interception");
        field.insertTextAtCaret ("X");
        if (field.getText() != "X") throw std::runtime_error ("Windows select-all must replace the entire image name");
        field.setText ("Longer name", false);
        field.setCaretPosition (3);
        if (! component.keyPressed (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
            || field.getHighlightedRegion() != juce::Range<int> (0, field.getText().length()))
            throw std::runtime_error ("platform select-all shortcut must select the whole name");
        field.insertTextAtCaret ("X");
        if (field.getText() != "X") throw std::runtime_error ("typing must replace the selected name");
    }
}
}
