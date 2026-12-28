// Included at file scope by PluginEditorObservatory.cpp.
// A stale meter alone cannot identify a removed PRE. Limit registry polling;
// require two equal offers before showing the single explicit action.
void KirinHyphaEditor::refreshMissingPairRepair (const KirinObservatoryFrame* frame)
{
    const bool eligible = isPost && frame && frame->version == KIRIN_OBSERVATORY_FRAME_VERSION
        && (frame->comparison_reason == KIRIN_COMPARISON_REASON_STALE
            || frame->comparison_reason == KIRIN_COMPARISON_REASON_PRE_INACTIVE)
        && ! informationBlockedByBlind();
    if (! eligible)
    {
        missingPairRepair.reset();
        missingPairRepairPending.reset();
        nextMissingPairRepairPoll = 0.0;
        return;
    }
    const auto now = nowSecs();
    if (now < nextMissingPairRepairPoll) return;
    nextMissingPairRepairPoll = now + 1.0;
    const auto next = processorRef.missingPairRepairOffer();
    if (next && missingPairRepairPending && *next == *missingPairRepairPending)
        missingPairRepair = next;
    else missingPairRepair.reset();
    missingPairRepairPending = next;
}

bool KirinHyphaEditor::offerMissingPairRepair (juce::String& footerText, bool recordBanner)
{
    const bool offered = footerText.isEmpty() && missingPairRepair.has_value() && ! recordBanner
        && ! informationBlockedByBlind();
    if (offered) footerText = "The selected PRE is not currently available.";
    return offered;
}

// The footer button is either the new-PRE rebind or, as before, Unpair after an automatic pair.
void KirinHyphaEditor::handleFooterAction()
{
    if (! feedbackStrip.repairActionVisible()) { unpairAutomaticNotice(); return; }
    const auto expected = missingPairRepair;
    if (expected && ! informationBlockedByBlind() && processorRef.repairMissingPair (*expected))
    {
        missingPairRepair.reset(); missingPairRepairPending.reset();
        comparisonActionAwaitingResult = true;
        comparisonActionAfterGeneration = comparisonObservedGeneration;
        nameField.setModelName (processorRef.pairDisplayName());
    }
    else showRefusal ("PRE choice changed. Open the PRE list again.");
}
