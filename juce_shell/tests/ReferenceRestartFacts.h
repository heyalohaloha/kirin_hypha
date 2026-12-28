#pragma once

#include "../src/reference_audition/ReferenceComparisonController.h"

// What a restart of B met, for the message of a check that waited for it.
inline juce::String referenceRestartFacts (hypha::reference_audition::ReferenceComparisonController& controller, float loudest)
{
    const auto now = controller.snapshot();
    const auto& role = now.referenceSelection;
    juce::String facts;
    facts << "loudest=" << juce::String (loudest) << " stage=" << int (now.pendingAudition.stage) << " slot=" << now.pendingAudition.slot
          << " reason=" << now.pendingAudition.reasonCode << " switching=" << now.switchingSlot << " audible=" << now.audibleComparisonSlot;
    if (role != nullptr)
        facts << " state=" << int (role->state) << " code=" << role->rejectionCode << " pages=" << int (role->auditionPages)
              << " buffered=" << int (role->auditionBuffered) << " gain=" << juce::String (role->appliedGainDb);
    return facts;
}
