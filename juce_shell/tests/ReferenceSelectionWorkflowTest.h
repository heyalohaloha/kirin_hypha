#pragma once
#include "../src/HyphaReferenceComponent.h"
#include <cstdlib>
#include <iostream>

namespace hypha::tests
{
inline void verifyReferenceSelectionWorkflow (reference_ui::State state)
{
    const auto require = [] (bool ok, const char* message)
    { if (! ok) { std::cerr << "Reference selection: " << message << '\n'; std::exit (EXIT_FAILURE); } };
    reference_ui::Component component;
    state.separateComparisons = true;
    state.versions = { { "v1", "Version 1" }, { "v2", "Version 2" } };
    state.versionId = "v1";
    auto* version = dynamic_cast<juce::ComboBox*> (component.findChildWithID ("reference-version"));
    auto* check = dynamic_cast<juce::ComboBox*> (component.findChildWithID ("reference-check"));
    auto* readout = dynamic_cast<juce::Label*> (component.findChildWithID ("reference-selection-value-1"));
    require (version && check && readout, "selectors and read-only value are owned by one component");
    for (const auto preset : observatory::sizePresets)
    {
        component.setPresentationContext (presentation::forEditor (preset.width, preset.height));
        component.setSize (preset.width, preset.height);
        state.comparisonSlot = 1; component.setState (state);
        state.comparisonSlot = 2; component.setState (state);
        if (preset.density == observatory::Density::inspection || preset.density == observatory::Density::standard)
        {
            auto* choice = component.findChildWithID ("reference-check-choice");
            auto* song = component.findChildWithID ("reference-check-song");
            require (choice && choice->isVisible() && ! choice->getBounds().isEmpty()
                         && song && song->isVisible() && ! song->getBounds().isEmpty()
                         && component.getLocalBounds().contains (choice->getBounds())
                         && component.getLocalBounds().contains (song->getBounds())
                         && ! choice->getBounds().intersects (song->getBounds())
                         && ! check->isVisible() && ! version->isVisible(),
                     "150% and 300% keep independent Check and Song choices reachable; V stays on its page");
        }
        else
            require (check->isVisible() && component.getLocalBounds().contains (check->getBounds()),
                     "the compact C selection remains reachable");
        const auto directory = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR", {});
        if (directory.isNotEmpty())
        {
            juce::Image preview (juce::Image::ARGB, preset.width, preset.height, true);
            juce::Graphics graphics (preview); component.paintEntireComponent (graphics, true);
            auto output = juce::File (directory).getChildFile ("reference-abc-" + juce::String (preset.width) + ".png").createOutputStream();
            require (output && output->setPosition (0) && output->truncate().wasOk()
                && juce::PNGImageFormat().writeImageToStream (preview, *output), "ABC preview written");
        }
    }
    // 300% の C の画面は V の選択を出さない（V の画面で選ぶ）ので、V の画面で確かめる。
    state.versions.resize (1); state.comparisonSlot = 1; component.setState (state);
    require (! version->isVisible() && readout->isVisible() && readout->getText() == "Version 1",
             "a known singleton is readable without a disabled input border");
    state.versionId = "not-in-library"; component.setState (state);
    require (version->isVisible() && version->isEnabled() && ! readout->isVisible()
        && version->getSelectedId() == 0, "missing stable ID requires an explicit selection, even with one option");
    int reselections = 0;
    component.onSelectVersion = [&] (const juce::String& id) {
        require (id == "v1", "reselection retains its real parent identity"); ++reselections;
    };
    state.versionId = "v1"; state.versionStep = reference_ui::SourceStep::savedChoiceUnavailable;
    for (const auto preset : observatory::sizePresets)
    {
        component.setPresentationContext (presentation::forEditor (preset.width, preset.height));
        component.setSize (preset.width, preset.height); component.setState (state);
        auto* choice = dynamic_cast<reference_ui::SelectionControl*> (version);
        require (choice && choice->isVisible() && choice->isEnabled() && ! readout->isVisible(),
                 "an unavailable saved singleton is an explicit recovery control at every size");
        const auto before = reselections; choice->choose (choice->getSelectedId());
        require (reselections == before + 1, "choosing the same option invokes recovery once");
        component.setState (state);
        require (reselections == before + 1, "model refresh does not perform recovery");
    }
    state.versionStep = reference_ui::SourceStep::ready; component.setState (state);
    dynamic_cast<reference_ui::SelectionControl*> (version)->choose (1);
    require (reselections == static_cast<int> (observatory::sizePresets.size()),
             "healthy read-only singleton cannot perform a hidden recovery action");
    state.versionId = "v1"; state.blindPhase = reference_ui::BlindPhase::active; component.setState (state);
    require (! readout->isVisible() && ! version->isVisible() && ! check->isVisible(),
             "read-only labels cannot disclose sources in Blind");
}
}
