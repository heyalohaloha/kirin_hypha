#include "HyphaReferenceComponent.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaReferenceStatusModel.h"

namespace hypha::reference_ui
{
void Component::syncSelectionControl (juce::ComboBox& box,
                                      const std::vector<SelectionOption>& options,
                                      const juce::String& selectedId)
{
    const std::array<juce::ComboBox*, 5> boxes { &presetBox, &versionBox, &checkBox, &candidateBox, &cueBox };
    for (size_t i = 0; i < boxes.size(); ++i)
        if (boxes[i] == &box) selectionReadouts[i].setVisible (false);
    // Song selectors store a presentation copy. Translate status, never a registered title.
    const auto labelAt = [&] (size_t index)
    {
        const auto& option = options[index];
        const auto& name = option.label;
        // C's no-candidate row has a Check ID ending in '/'; a title may spell the same words.
        if (&box == &checkSongBox && option.id.endsWithChar ('/') && name == "NO SOURCE IN KIRIN OS")
            return i18n::tr ("NO SOURCE IN KIRIN OS");
        if (&box != &songBox || index >= current.songFacts.size()) return name;
        const auto& fact = current.songFacts[index];
        // 選んでいる B の曲の準備が失敗した時は「準備中」と言わない（待てば良いと読める）。
        const bool failed = current.comparisonSlot == 3 && option.id == current.songId && preparationFailed (current.rolePreparation);
        const auto* failure = ! failed ? nullptr
            : current.rolePreparation.reason == "analysis_failed" ? "ANALYSIS FAILED" : "NOT FOUND";
        if (const auto* state = failure != nullptr ? failure : fact.sourceMissing ? "NOT FOUND" : ! fact.prepared ? "PREPARING" : nullptr)
            return name + "   " + i18n::tr (state);
        return name;
    };
    bool same = box.getNumItems() == static_cast<int> (options.size());
    for (int index = 0; same && index < box.getNumItems(); ++index)
        same = box.getItemText (index) == labelAt (static_cast<size_t> (index));
    if (! same)
    {
        box.clear (juce::dontSendNotification);
        for (size_t index = 0; index < options.size(); ++index)
            box.addItem (labelAt (index), static_cast<int> (index) + 1);
    }
    if (auto* control = dynamic_cast<SelectionControl*> (&box))
    {
        std::vector<SelectionControl::Row> rows;
        for (const auto& option : options)
        {
            // Only C candidate selection binds a prepared revision. A moving caption is not identity.
            auto key = option.id;
            if (&box == &candidateBox)
                key = juce::String (option.id.length()) + ":" + option.id + option.revisionId;
            rows.push_back ({ key, option.elsewhere });
        }
        control->setRows (std::move (rows));
    }
    int selected = 0;
    for (size_t index = 0; index < options.size(); ++index)
        if (options[index].id == selectedId)
            selected = static_cast<int> (index) + 1;
    box.setSelectedId (selected, juce::dontSendNotification);
    const auto recovery = [] (SourceStep step) {
        return step == SourceStep::savedChoiceUnavailable || step == SourceStep::reattachChooseSource
            || step == SourceStep::sourceChanged
            || step == SourceStep::sourceFormatChanged || step == SourceStep::sourceUnopenable
            || step == SourceStep::sourceUnavailable || step == SourceStep::sourceReadBlocked || step == SourceStep::channelsDiffer
            || step == SourceStep::sourceRecordMismatch || step == SourceStep::sourceRecordUnsupported
            || step == SourceStep::publicationInvalid || step == SourceStep::attention;
    };
    const bool retry = recovery (&box == &versionBox ? current.versionStep : current.checkStep);
    unavailable::set (box, options.size() > 1 || (options.size() == 1 && (selected == 0 || retry)),
                      options.empty() ? "Nothing to choose yet" : "Only one option");
    if (&box == &versionBox)
    {
        auto description = i18n::tr (stepText (current.versionStep));
        const auto step = description;
        if (selected > 0 && (current.versionStep == SourceStep::savedChoiceUnavailable
                            || current.versionStep == SourceStep::reattachChooseSource))
            description += ". " + i18n::tr ("Select the current Version again to reconnect.");
        if (! box.isEnabled())
            description += ". " + i18n::tr (options.empty() ? "Nothing to choose yet" : "Only one option");
        const bool extra = description != step; // 再接続・選べない理由がある時だけ説明を足して見せる
        description += ". " + i18n::tr (help_text::versionMixContext);
        box.setDescription (description);
        box.setTooltip (extra ? description : juce::String (help_text::versionMixContext));
    }
}

bool Component::selectionVisible (const juce::ComboBox& box) const
{
    const std::array<const juce::ComboBox*, 5> boxes { &presetBox, &versionBox, &checkBox, &candidateBox, &cueBox };
    for (size_t i = 0; i < boxes.size(); ++i)
        if (boxes[i] == &box) return box.isVisible() || selectionReadouts[i].isVisible();
    return false;
}

void Component::layoutSelectionReadouts()
{
    const std::array<juce::ComboBox*, 5> boxes { &presetBox, &versionBox, &checkBox, &candidateBox, &cueBox };
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        auto& box = *boxes[i]; auto& label = selectionReadouts[i];
        const bool shown = box.isVisible() || label.isVisible();
        const bool readOnly = ! box.isEnabled() && box.getNumItems() == 1 && box.getSelectedId() > 0;
        label.setBounds (box.getBounds());
        // A known singleton is plain text, not a picker. Its value and
        // accessibility name must not include the picker's visual caption.
        label.setText (box.getText(), juce::dontSendNotification);
        label.setFont (displayTextFont (box.getText(), presentationContext, typography::TextRole::readout,
                                       typography::Composition::information));
        label.setTitle (box.getTitle());
        label.setDescription (box.getDescription());
        label.setTooltip (box.getText());
        label.setVisible (shown && readOnly);
        box.setVisible (shown && ! readOnly);
    }
}

juce::String Component::selectedOptionId (const juce::ComboBox& box,
                                          const std::vector<SelectionOption>& options)
{
    const int index = box.getSelectedId() - 1;
    return index >= 0 && index < static_cast<int> (options.size())
        ? options[static_cast<size_t> (index)].id : juce::String {};
}

}
