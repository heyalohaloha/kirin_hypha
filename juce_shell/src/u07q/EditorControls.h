#if defined (KIRIN_HYPHA_U07Q)
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include "../HyphaLanguage.h"

namespace hypha::u07q
{
// Only the entry to existing qualification actions. Not a Start or permission control.
class EditorControls final : public juce::Component
{
public:
    static constexpr int height = 30;
    void bind (bool post, std::function<void (int)> action)
    {
        if (count != 0) return;
        const auto first = post ? 3u : 0u;
        count = post ? 2u : 3u;
        for (unsigned i = 0; i < count; ++i)
        {
            auto& button = buttons[i];
            const auto spec = entries[first + i];
            names[i] = spec.name;
            help[i] = spec.help;
            button.setComponentID (spec.id);
            button.onClick = [this, action, menuId = spec.menuId]
            {
                if (isShowing() && action) action (menuId);
            };
            addAndMakeVisible (button);
        }
        refreshLanguage();
        resized();
    }

    void refreshLanguage()
    {
        const auto revision = i18n::revision();
        if (count == 0 || (haveLanguage && languageRevision == revision)) return;
        haveLanguage = true;
        languageRevision = revision;
        for (unsigned i = 0; i < count; ++i)
        {
            const auto name = i18n::tr (names[i]);
            buttons[i].setButtonText (name);
            buttons[i].setTitle (name);
            buttons[i].setTooltip (i18n::tr (help[i]));
        }
    }

    void resized() override
    {
        const auto strip = getLocalBounds().reduced (5, 3);
        for (unsigned i = 0; i < count; ++i)
        {
            const auto left = strip.getWidth() * static_cast<int> (i) / static_cast<int> (count);
            const auto right = strip.getWidth() * static_cast<int> (i + 1) / static_cast<int> (count);
            buttons[i].setBounds (strip.withTrimmedLeft (left).withWidth (right - left).reduced (2, 0));
        }
    }

private:
    struct Entry { int menuId; const char* id; const char* name; const char* help; };
    static constexpr std::array<Entry, 5> entries {{
        { 700, "u07q-700-source-pre", "700 Source PRE", "Use as source PRE" },
        { 701, "u07q-701-observe-a", "701 Observe A", "Passive A after PRE" },
        { 702, "u07q-702-observe-b", "702 Observe B", "Passive B after POST" },
        { 703, "u07q-703-save-observation", "703 Save observation", "Save passive settings / reset series" },
        { 704, "u07q-704-prepare-signal", "704 Prepare SIGNAL", "Prepare next SIGNAL take" },
    }};
    std::array<juce::TextButton, 3> buttons;
    std::array<juce::String, 3> names, help;
    unsigned count = 0, languageRevision = 0;
    bool haveLanguage = false;
};
}
#endif
