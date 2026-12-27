#pragma once
#include <juce_core/juce_core.h>
#include "HyphaQueuedStartText.h"
#include "reference_audition/ReferenceHeldAttenuation.h"

namespace hypha::live_compare_ui
{
// The one press waiting for the A/B tail, and the pair it was pressed for (PluginEditorAfterTail.cpp).
struct AfterTailWait
{
    AfterTail action = AfterTail::none;
    juce::String pairKey;                // the pair it was pressed for
    std::uint64_t ticket = 0;            // restore and pairing generation at the press (checked again at the start)
    double since = 0.0;
    reference_audition::WaitedPress press; // V, C, B: what macOS refuses while it waits is the answer to this press

    // The same button pressed again and refused: that press is answered, and the earlier one does not come back later.
    // Another button's wait is not touched.
    void answered (AfterTail pressed) { if (action == pressed) *this = {}; }
};
constexpr int referenceSlotOf (AfterTail action) noexcept
{ return action == AfterTail::referenceV ? 1 : action == AfterTail::referenceC ? 2 : action == AfterTail::referenceB ? 3 : 0; }
}
