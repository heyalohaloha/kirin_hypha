#include "HyphaReferenceNavigationModel.h"
#include "HyphaReferenceCueSummary.h"
#include "HyphaReferenceVersionPage.h"
#include "HyphaMainFrame.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaLanguage.h"
#include "HyphaKirinPopupMenu.h"

#include <algorithm>

// C（CHECK）は Check を一つ選び、主の比較と再生方法を出す。詳しい比較と時間軸は表示だけを開閉する。
// V の選択は V の画面にだけ出す。C はいずれの大きさでもそのまま使う。
namespace hypha::reference_ui
{
namespace
{
constexpr int closeChartDetails = 100;
constexpr int adjustChartOffset = 101;
class ChartOffsetRow final : public juce::PopupMenu::CustomComponent
{
public:
    ChartOffsetRow (const juce::String& initial)
        : juce::PopupMenu::CustomComponent (false)
    {
        label.setText (i18n::tr ("Offset"), juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centredLeft);
        label.setColour (juce::Label::textColourId, COL_NORMAL);
        addAndMakeVisible (label);
        value.setButtonText (initial);
        const char* ids[] { "chart-offset-back", "chart-offset-reset", "chart-offset-ahead" };
        const juce::String names[] { i18n::tr ("Move back"),
            i18n::tr ("Reset offset"),
            i18n::tr ("Move ahead") };
        int index = 0;
        for (auto* button : { &back, &value, &ahead })
        {
            button->setComponentID (ids[index]);
            button->setTitle (names[index++]);
            button->setWantsKeyboardFocus (true);
            button->setExplicitFocusOrder (index);
            addAndMakeVisible (*button);
        }
        setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);
        back.setRepeatSpeed (400, 80); ahead.setRepeatSpeed (400, 80);
    }
    void getIdealSize (int& width, int& height) override { width = 238; height = 34; }
    void resized() override
    {
        auto row = getLocalBounds().reduced (6, 3);
        label.setBounds (row.removeFromLeft (61));
        back.setBounds (row.removeFromLeft (36)); row.removeFromLeft (4);
        ahead.setBounds (row.removeFromRight (36)); row.removeFromRight (4);
        value.setBounds (row);
    }
    juce::TextButton back { "-" }, value, ahead { "+" };
private:
    juce::Label label;
};

}

juce::String Component::compactChartName (const juce::String& binding)
{
    if (binding == "spectrum_full") return i18n::tr ("FREQ");
    if (binding == "spectrum_low") return i18n::tr ("LOW");
    return binding.toUpperCase();
}

bool Component::compactChartOffset() const
{
    return standardCheckChart() && detailsOpen && current.followA && ! current.checks.empty() && ! listeningCheck();
}

void Component::openCompactChartMenu()
{
    if (! standardCheckChart() || ! detailsOpen || listeningCheck() || compactChartMenuActive
        || (pageCurrent && ! pageCurrent (current.comparisonSlot))) return;
    juce::PopupMenu menu;
    menu.setLookAndFeel (&hypha::kirin_popup::appearance());
    const auto bindings = current.viewBindings;
    const auto checkId = current.checkId;
    const auto cueId = current.cueId;
    const auto count = juce::jmin (3, static_cast<int> (bindings.size()));
    for (int index = 0; index < count; ++index)
        menu.addItem (index + 1, compactChartName (bindings[static_cast<size_t> (index)]),
                      true, current.checkChartIndex == index);
    if (count > 0) menu.addSeparator();
    const auto epoch = ++chartMenuEpoch;
    if (compactChartOffset())
    {
        auto row = std::make_unique<ChartOffsetRow> ( followOffsetText (current.followOffsetSeconds));
        chartOffsetValue = &row->value;
        const juce::Component::SafePointer<Component> owner (this);
        const auto invoke = [owner, checkId, cueId, bindings, epoch] (size_t index)
        {
            if (owner == nullptr || owner->chartMenuEpoch != epoch || ! owner->compactChartMenuActive
                || ! owner->compactChartOffset() || owner->current.checkId != checkId
                || owner->current.cueId != cueId || owner->current.viewBindings != bindings) return;
            if (auto& action = owner->playbackButtons[index].onClick; action) action();
        };
        row->back.onClick = [invoke] { invoke (2); };
        row->value.onClick = [invoke] { invoke (3); };
        row->ahead.onClick = [invoke] { invoke (4); };
        menu.addCustomItem (adjustChartOffset, std::move (row));
        menu.addSeparator();
    }
    menu.addItem (closeChartDetails, i18n::tr ("Close Details"));
    const juce::Component::SafePointer<Component> self (this);
    compactChartMenuActive = true;
    const auto chosen = [self, checkId, cueId, bindings, count, epoch] (int result)
    {
        if (self == nullptr || self->chartMenuEpoch != epoch) return;
        self->compactChartMenuActive = false;
        self->chartOffsetValue = nullptr;
        if (! self->standardCheckChart() || ! self->detailsOpen || self->listeningCheck()
            || self->current.checkId != checkId || self->current.cueId != cueId || self->current.viewBindings != bindings
            || (self->pageCurrent && ! self->pageCurrent (self->current.comparisonSlot))) return;
        if (result == closeChartDetails)
        {
            self->detailsOpen = false;
            self->setState (State (self->current));
        }
        else if (result >= 1 && result <= count)
        {
            self->current.checkChartIndex = result - 1;
            self->setState (State (self->current));
        }
        if (self->detailsButton.isShowing() && self->detailsButton.getPeer() != nullptr) self->detailsButton.grabKeyboardFocus();
    };
    const auto options = juce::PopupMenu::Options().withTargetComponent (&detailsButton);
    if (presentCompactChartMenu) presentCompactChartMenu (menu, options, chosen);
    else menu.showMenuAsync (options, chosen);
}

}
