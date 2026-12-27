#pragma once
#include "HyphaLanguage.h"
#include "HyphaTextButton.h"
#include "HyphaTheme.h"
#include "HyphaUnavailableReason.h"
#include "HyphaMeasureFileWorker.h" // the editor that owns this sheet also owns the save worker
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
        choose.setExplicitFocusOrder (1);
        save.setExplicitFocusOrder (2);
        cancel.setExplicitFocusOrder (3);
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
        row (location(), typography::TextRole::body, COL_TEXT_SECONDARY, 20);
        for (const auto& line : nameLines (area.getWidth()))
            row (line, typography::TextRole::body, COL_NORMAL, 18, text_style::LabelPolicy::fixed);
        g.setColour (COL_TEXT_SECONDARY);
        g.setFont (labelFont (context, typography::TextRole::body));
        text_style::drawLines (g, exportPurpose(), area.removeFromTop (purposeHeight (area.getWidth())),
                               juce::Justification::centredLeft, 2);
    }
    void resized() override
    {
        const auto area = getLocalBounds().reduced (8);
        const auto width = juce::jmin (486, area.getWidth());
        context = presentation::forEditor (width, juce::jmin (146, area.getHeight()));
        const auto textWidth = width - 24;
        const auto height = 16 + 24 + 20 + 18 * nameLines (textWidth).size() + purposeHeight (textWidth) + 38;
        panel = area.withSizeKeepingCentre (width, juce::jmin (juce::jmax (146, height), area.getHeight()));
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
        auto spoken = i18n::tr (location());
        if (defaultFile != juce::File {})
            spoken << ": " << defaultFile.getFileName() << (automatic ? " " + i18n::tr ("and .csv") : juce::String {});
        setDescription (spoken + ". " + i18n::tr (exportPurpose()));
        for (auto* button : { &save, &choose, &cancel })
        {
            button->setPresentationContext (context);
            button->setTitle (button->displayedText());
        }
    }
    std::function<void()> onDefault, onChoose, onCancel;
private:
    const char* location() const noexcept
    {
        if (defaultFile == juce::File {}) return "Choose a save location";
        return automatic ? "Saves 2 files in Documents" : "Save in Documents";
    }
    // The CSV takes the same name, so both files are named; on a narrow sheet on two lines.
    juce::StringArray nameLines (int width) const
    {
        if (defaultFile == juce::File {}) return {};
        const auto name = defaultFile.getFileName();
        if (! automatic) return { name };
        const auto table = i18n::tr ("and .csv");
        const auto both = name + " " + table;
        const auto font = labelFont (context, typography::TextRole::body);
        if (text_style::shownWidth (font, both, text_style::LabelPolicy::fixed) <= static_cast<float> (width)) return { both };
        return { name, table };
    }
    int purposeHeight (int width) const
    {
        const auto font = labelFont (context, typography::TextRole::body);
        return juce::jlimit (18, 36, juce::roundToInt (std::ceil (text_style::shownWrappedHeight (exportPurpose(), font, width))));
    }
    const char* exportPurpose() const noexcept
    {
        return automatic ? "Open .hyphameasure in Kirin OS, .csv in a spreadsheet" : "Open .hyphameasure in Kirin OS (no CSV)";
    }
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
