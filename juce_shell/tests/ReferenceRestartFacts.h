#pragma once

#include <cstdlib>
#include <iostream>

#include "../src/reference_audition/ReferenceComparisonController.h"
#include "../src/reference_audition/ReferenceTestCommitObserver.h"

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

// A stop takes B or C off the audio at once. The worker gets it ready again at its next looks (counted from the reset
// before the stop), not at the periodic one 50 looks later: playing again soon after a stop brings B back without a delay.
inline void requireStoppedReferencePreparedAgain (hypha::reference_audition::RuntimeV2Controller& role)
{
    namespace ref = hypha::reference_audition;
    const auto reached = ref::waitForReferenceTestCaptureTurns (&role, 10);
    const auto pages = role.snapshot().auditionPages;
    ref::resetReferenceTestCaptureTurns (nullptr);
    if (reached && pages != ref::AuditionPageState::positionUnknown) return;
    std::cerr << "a stopped reference is not prepared again at the worker's next looks: turns=" << reached << " pages=" << int (pages) << '\n';
    std::exit (EXIT_FAILURE);
}
