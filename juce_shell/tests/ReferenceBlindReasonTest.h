#pragma once

#include "ReferenceGuideContractTest.h"
#include "ReferenceControlLookup.h"
#include "../src/HyphaReferenceRuntimeStatus.h"
#include "../src/HyphaUnavailableReason.h"

namespace hypha::tests
{
inline void verifyReferenceBlindReason()
{
    using reference_guide_contract::require;
    auto state = reference_guide_contract::named ("ready");
    state.comparisonSlot = 1;
    state.blindPhase = reference_ui::BlindPhase::unavailable;
    state.versionReady = state.versionArmable = false;
    state.versionStep = reference_ui::SourceStep::noMatchingPassage;
    for (const auto size : observatory::sizePresets)
    {
        state.blindLargeScreen = size.width >= 900;
        auto approval = state;
        approval.separateComparisons = approval.libraryReceived = approval.versionArmable = true;
        approval.versionId = "v1";
        approval.osAccess = os_access::State::ready;
        approval.playbackWait = reference_ui::PlaybackWait::unknown;
        require (reference_ui::canArmVersionBlind (approval), "the same selection can arm without attenuation");
        approval.blindLowerAApprovalRequired = true;
        approval.blindRequiredAAttenuationDb = 3.5;
        const auto offer = reference_ui::runtimeStatus ({}, approval);
        require (offer.action.kind == reference_ui::ActionKind::approveBlindLowerA
                 && offer.actionText == "LOWER A 3.5 dB & START" && ! reference_ui::canArmVersionBlind (approval),
                 "all V sizes require the same explicit headroom approval");
        approval.action = offer.action;
        approval.actionText = offer.actionText;
        reference_ui::Component panel;
        panel.setPresentationContext (presentation::forEditor (size.width, size.height));
        panel.setSize (size.width - 12, size.width == 900 ? 470 : size.height - 64);
        panel.setState (state);
        if (! state.blindLargeScreen)
        {
            auto* details = dynamic_cast<juce::Button*> (findReferenceControl (panel, "reference-check-details"));
            require (details != nullptr && details->isVisible(), "compact V offers details");
            panel.setVisible (true);
            require (panel.requestVersionBlind() == reference_ui::unavailableText (state, true)
                     && details->getToggleState(),
                     "a chosen Version opens Details and reports the button reason");
        }
        auto* blind = dynamic_cast<juce::Button*> (findReferenceControl (panel, "reference-blind"));
        require (blind != nullptr && blind->isVisible() && ! blind->isEnabled(), "unavailable Version Blind stays visible and disabled");
        require (unavailable::reasonAt (blind) == reference_ui::unavailableText (state, true)
                     && unavailable::reasonAt (blind).isNotEmpty(), "disabled Version Blind keeps its reason at every size");
        require (panel.requestVersionBlind() == unavailable::reasonAt (blind),
                 "Version Blind shortcut reports the button reason");
        auto missing = state;
        missing.versionId.clear();
        panel.setState (missing);
        require (panel.requestVersionBlind() == "Choose a Version in V", "missing choice asks for a Version");
        panel.setState (approval);
        auto* action = dynamic_cast<juce::Button*> (findReferenceControl (panel, "reference-action"));
        require (action && action->isVisible() && action->isEnabled() && action->getHeight() >= 18
                 && panel.getLocalBounds().contains (panel.getLocalArea (action, action->getLocalBounds())),
                 "approval stays in the panel at every size");
        int starts = 0, approvals = 0;
        panel.onStartBlind = [&] { ++starts; };
        panel.onAction = [&] { ++approvals; };
        panel.setVisible (true);
        auto* details = dynamic_cast<juce::Button*> (findReferenceControl (panel, "reference-check-details"));
        if (! state.blindLargeScreen)
        {
            require (details && details->getToggleState(), "the compact V details are open");
            details->onClick();
            panel.pageCurrent = [] (int) { return false; };
            require (panel.requestVersionBlind().isNotEmpty() && ! blind->isVisible() && starts == 0 && approvals == 0,
                     "a shortcut for a stale page cannot open details or choose a source");
            panel.pageCurrent = [] (int slot) { return slot == 1; };
        }
        require (panel.requestVersionBlind() == "Press LOWER A & START to begin"
                 && blind->isVisible() && ! blind->isEnabled() && starts == 0 && approvals == 0,
                 "the shortcut explains the approval and never grants it");
        auto armable = approval;
        armable.blindLowerAApprovalRequired = false;
        armable.blindRequiredAAttenuationDb = 0.0;
        armable.action = {};
        armable.actionText.clear();
        panel.setState (armable);
        if (! state.blindLargeScreen)
        {
            details->onClick();
            panel.setVisible (false);
            require (panel.requestVersionBlind().isNotEmpty() && ! blind->isVisible() && starts == 0,
                     "a covered compact V page does not reveal or start Blind");
            panel.setVisible (true);
        }
        require (panel.requestVersionBlind().isEmpty() && blind->isVisible() && blind->isEnabled()
                 && starts == 1 && approvals == 0, "one shortcut reveals and requests the armable Version once");
    }
}
}
