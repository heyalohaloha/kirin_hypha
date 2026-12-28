void KirinHyphaEditor::refreshComparisonNotice (const KirinObservatoryFrame& frame)
{
    if (processorRef.restoredPairNeedsChoice()
        && processorRef.pairStatus() == KIRIN_PAIR_STATUS_PAIRED
        && processorRef.pairedPreInstanceId().isNotEmpty())
        processorRef.dismissRestoredPairChoice();
    // Retire only the comparison notice for a newly confirmed current measurement.
    // A stale frame cannot clear a later notice, and other toasts have their own scope.
    if (comparisonNoticeReason != KIRIN_COMPARISON_REASON_NONE
        && frame.comparison_generation >= comparisonObservedGeneration
        && frame.comparison_state == KIRIN_COMPARISON_STATE_ACTIVE
        && frame.comparison_reason == KIRIN_COMPARISON_REASON_NONE)
    {
        comparisonNoticeReason = KIRIN_COMPARISON_REASON_NONE;
        toastText.clear(); toastUntil = 0.0;
    }
    comparisonObservedGeneration = juce::jmax (
        comparisonObservedGeneration, frame.comparison_generation);
    if (frame.comparison_reason != KIRIN_COMPARISON_REASON_PRE_INACTIVE) comparisonPreInactiveSince = 0.0;
    if (comparisonActionAwaitingResult
        && frame.comparison_generation > comparisonActionAfterGeneration)
    {
        if (frame.comparison_state == KIRIN_COMPARISON_STATE_ACTIVE)
            comparisonActionAwaitingResult = false;
        else if (hypha::comparison_presentation::notifiesExplicitAction (
                     frame.comparison_state, frame.comparison_reason))
        {
            // Inactive measurement snapshots can lag PRE's timing/PCM publication at startup.
            // Do not turn that independent measurement state into a LISTEN producer diagnosis.
            if (frame.comparison_reason == KIRIN_COMPARISON_REASON_PRE_INACTIVE
                && processorRef.liveCompareStatus().active)
            {
                comparisonActionAwaitingResult = false; // LISTEN owns the remedy; do not defer it past END.
                return;
            }
            // PRE's first Active publication can trail POST's (a project just opened, PLAY just pressed,
            // a quiet passage). Say PRE is stopped only once it has stayed inactive for 2 s.
            if (frame.comparison_reason == KIRIN_COMPARISON_REASON_PRE_INACTIVE)
            {
                const auto now = nowSecs();
                if (comparisonPreInactiveSince <= 0.0) comparisonPreInactiveSince = now;
                if (now - comparisonPreInactiveSince < 2.0) return;
            }
            if (refusalOnStatus()) return; // looked at again when the refusal leaves, with the state of that moment
            showToast (hypha::comparison_presentation::statusText (frame.comparison_state, frame.comparison_reason));
            comparisonNoticeReason = frame.comparison_reason;
            comparisonActionAwaitingResult = false;
        }
    }
}
