#pragma once
#include "HyphaLanguage.h"
#include "HyphaTextButton.h"
#include "HyphaTheme.h"
#include "HyphaUnavailableReason.h"
#include <functional>
#include <utility>

namespace hypha::measure_open
{
class SaveSheet final : public juce::Component
{
public:
    SaveSheet()
    {
        setComponentID ("measure-save-sheet");
        setTitle (i18n::tr ("Save the measurement result"));
        setFocusContainerType (FocusContainerType::keyboardFocusContainer);
        save.setComponentID ("measure-save-default");
        choose.setComponentID ("measure-save-other-location");
        cancel.setComponentID ("measure-save-cancel");
        save.setColour (juce::TextButton::textColourOffId, COL_FLORA_BR);
        save.onClick = [this] { invoke (onDefault); };
        choose.onClick = [this] { invoke (onChoose); };
        cancel.onClick = [this] { invoke (onCancel); };
        for (auto* button : { &save, &choose, &cancel })
        {
            button->setWantsKeyboardFocus (true);
            addAndMakeVisible (*button);
        }
        setVisible (false);
    }
    void present (juce::Rectangle<int> owner, juce::File target, bool autoResult)
    {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        priorFocus = focused != nullptr && getParentComponent() != nullptr && getParentComponent()->isParentOf (focused) ? focused : nullptr;
        defaultFile = std::move (target);
        automatic = autoResult;
        ::hypha::unavailable::set (save, defaultFile != juce::File {}, "Choose a save location");
        setBounds (owner);
        setVisible (true);
        resized();
        toFront (false);
        if (isShowing()) (save.isEnabled() ? save : choose).grabKeyboardFocus();
    }
    void dismiss()
    {
        const auto returnFocus = hasKeyboardFocus (true);
        setVisible (false);
        defaultFile = juce::File {};
        onDefault = onChoose = onCancel = {};
        if (returnFocus && priorFocus != nullptr && priorFocus->isShowing()) priorFocus->grabKeyboardFocus();
        priorFocus = nullptr;
    }
    bool keyPressed (const juce::KeyPress& key) override
    {
        if (! key.isKeyCode (juce::KeyPress::escapeKey) || ! isVisible()) return false;
        invoke (onCancel);
        return true;
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (BG.withAlpha (0.60f));
        const auto shape = panel.toFloat().reduced (0.5f);
        g.setColour (kFieldFill);
        g.fillRoundedRectangle (shape, 8.f);
        g.setColour (COL_FLORA.withAlpha (0.58f));
        g.drawRoundedRectangle (shape, 8.f, 1.f);
        auto area = panel.reduced (12, 8);
        const auto row = [&] (const juce::String& text, typography::TextRole role, juce::Colour color, int height,
                               text_style::LabelPolicy policy = text_style::LabelPolicy::localized)
        {
            g.setColour (color);
            g.setFont (labelFont (context, role));
            text_style::drawText (g, text, area.removeFromTop (height).toFloat(), juce::Justification::centredLeft, true, policy);
        };
        row ("Save the measurement result", typography::TextRole::sectionTitle, COL_NORMAL, 24);
        row (defaultFile == juce::File {} ? "Choose a save location" : "Save in Documents",
             typography::TextRole::body, COL_TEXT_SECONDARY, 20);
        if (defaultFile != juce::File {})
            row (defaultFile.getFileName(), typography::TextRole::body, COL_NORMAL, 18, text_style::LabelPolicy::fixed);
        if (automatic)
            row ("A CSV will be saved beside the result", typography::TextRole::body, COL_TEXT_SECONDARY, 18);
    }
    void resized() override
    {
        const auto area = getLocalBounds().reduced (8);
        panel = area.withSizeKeepingCentre (juce::jmin (486, area.getWidth()), juce::jmin (146, area.getHeight()));
        context = presentation::forEditor (panel.getWidth(), panel.getHeight());
        auto row = panel.reduced (10, 8).removeFromBottom (30);
        const auto compact = row.getWidth() < 360;
        const auto cancelWidth = compact ? 72 : 90;
        const auto saveWidth = compact ? 74 : 110;
        cancel.setBounds (row.removeFromRight (cancelWidth));
        row.removeFromRight (4);
        save.setBounds (row.removeFromRight (saveWidth));
        row.removeFromRight (4);
        choose.setBounds (row.withWidth (juce::jmin (166, row.getWidth())));
        setTitle (i18n::tr ("Save the measurement result"));
        setDescription (defaultFile == juce::File {} ? i18n::tr ("Choose a save location")
            : i18n::tr ("Save in Documents") + ": " + defaultFile.getFileName());
        for (auto* button : { &save, &choose, &cancel })
        {
            button->setPresentationContext (context);
            button->setTitle (button->displayedText());
        }
    }
    std::function<void()> onDefault, onChoose, onCancel;
private:
    void invoke (const std::function<void()>& action)
    {
        if (! isVisible()) return;
        const auto callback = action;
        if (callback) callback();
    }
    juce::File defaultFile;
    juce::Component::SafePointer<juce::Component> priorFocus;
    bool automatic {};
    juce::Rectangle<int> panel;
    presentation::Context context = presentation::defaultContext();
    HyphaTextButton save { "Save result" }, choose { "Change location..." }, cancel { "Cancel" };
};
}
