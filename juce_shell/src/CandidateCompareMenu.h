#include "HyphaCandidatePlacementCard.h"
#include "HyphaPairLabels.h"
#include "HyphaWatchReferenceState.h"
// Included once by PluginEditorLiveCompare.cpp. A/B uses the ordinary LIVE controls thereafter.
#if ! KIRIN_HYPHA_PRE_DISPLAY
void KirinHyphaEditor::showCandidateCompareMenu()
{
    if (processorRef.isRecording())
    { showRefusal ("A/B: finish Record first"); return; }
    const auto original = processorRef.pairedPreInstanceId();
    if (original.isEmpty()) { showRefusal ("Choose the PRE first"); showCandidateMenu(); return; }
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    menu.addSectionHeader ("A/B: PRE2");
    juce::Array<KirinHyphaProcessorBase::PreCandidate> choices;
    chainWatchMenu = {};
    chainWatchMenuUntil = nowSecs() + 10.0;
    chainWatchMenuTicket = processorRef.restoreOrPairTicket();
    bool preComplete = false, claimsComplete = false;
    const auto candidates = processorRef.enumeratePreCandidatesForMenu (&preComplete);
    const auto claims = processorRef.enumeratePostPairClaims (&claimsComplete);
    if (! preComplete || ! claimsComplete)
    {
        showRefusal ("Incomplete PRE list. Reopen the list to check connections.");
        return;
    }
    const hypha::pair_labels::MenuLabelIndex labelIndex (candidates);
    const hypha::pair_labels::ClaimIndex claimIndex (processorRef.instanceId(), claims);
    for (const auto& candidate : candidates)
        if (candidate.instanceId != original)
        {
            choices.add (candidate);
            // Marked, not refused: the chain is the listener's to arrange.
            const auto claimed = claimIndex.claimed(candidate);
            if (! claimed) chainWatchMenu.availability = 1u;
            menu.addItem (choices.size(), (claimed ? "In use by another POST: " : "")
                + labelIndex.label (candidate));
        }
    if (choices.isEmpty()) { showRefusal ("A/B: add PRE2 between A and B"); return; }
    if (!chainWatchMenu.availability) chainWatchMenu.availability = 2u;
    const auto ticket = chainWatchMenuTicket; // the PRE2 snapshot was built for this ticket
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&observatoryView.candidateAnchor())
        .withDeletionCheck (*this).withMinimumWidth (260).withMaximumNumColumns (1),
        [safe, choices, ticket] (int selected)
        {
            if (safe == nullptr || selected < 1 || selected > choices.size()) return;
            safe->confirmCandidateCompare (choices[selected - 1].instanceId, ticket);
        });
}

void KirinHyphaEditor::confirmCandidateCompare (const juce::String& pre2, std::uint64_t ticket)
{
    if (ticket != processorRef.restoreOrPairTicket())
    {
        if (! informationBlockedByBlind()) showRefusal ("The PRE pair changed. Open A/B again.");
        return;
    }
    chainWatchMenu = {};
    chainWatchMenu.opaque_pre2 = hypha::watch_reference_state::opaque ("pre2", pre2);
    chainWatchMenu.placement = 1u; chainWatchMenu.phase = 1u; chainWatchMenu.reason = 1u;
    chainWatchMenuUntil = nowSecs() + 10.0; chainWatchMenuTicket = ticket;
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    auto card = std::make_unique<hypha::candidate_compare::PlacementCard> (
        hypha::presentation::forEditor (getWidth(), getHeight()));
    const auto cardText = card->getTitle();
    menu.addCustomItem (2, std::move (card), nullptr, cardText);
    menu.addColouredItem (1, "START A/B", hypha::select_menu::champagne);
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&observatoryView.candidateAnchor())
        .withDeletionCheck (*this).withMinimumWidth (280).withMaximumNumColumns (1),
        [safe, pre2, ticket] (int selected)
        {
            if (safe == nullptr) return;
            if (ticket != safe->processorRef.restoreOrPairTicket())
            {
                if (selected == 1 && ! safe->informationBlockedByBlind())
                    safe->showRefusal ("The PRE pair changed. Open A/B again.");
                return;
            }
            if (selected != 1) { safe->chainWatchMenu = {}; return; }
            safe->startCandidateConfirmed (pre2, ticket);
        });
}
void KirinHyphaEditor::startCandidateConfirmed (const juce::String& pre2, std::uint64_t ticket, bool waitForReturn)
{
    const auto result = processorRef.startCandidateCompare (pre2, true, ticket);
    using S = hypha::live_compare::StartResult;
    const bool willWait = waitForReturn && (result == S::returnRequired || result == S::returnPending);
    if (result == S::started || willWait)
    {
        // Opening, dismissing or failing the menu is not a newer playback choice.
        liveCompareStartAfterReturnCandidate.clear();
        liveCompareStartAfterReturnUntil = 0.0;
        afterTail = {};
    }
    chainWatchMenu.opaque_pre2 = hypha::watch_reference_state::opaque ("pre2", pre2);
    chainWatchMenuTicket = ticket; chainWatchMenuUntil = nowSecs() + 10.0;
    chainWatchMenu.placement = 2u;
    chainWatchMenu.phase = result == S::started ? 2u : result == S::returnRequired || result == S::returnPending ? 1u : 4u;
    chainWatchMenu.reason = result == S::formatChanged ? 4u : result == S::returnRequired || result == S::returnPending ? 5u
        : result == S::comparisonBusy ? 3u : result == S::preUnavailable || result == S::notReady ? 2u
        : result == S::unsupportedLayout ? 8u : result == S::noPair ? 9u : result == S::preMultiMono ? 10u : 0u;
    // The return retry reuses the menu row; it must not inherit an older format refusal.
    chainWatchMenu.format_state = result == S::formatChanged ? 2u : 0u;
    const auto generation = processorRef.liveCompareStatus().sessionGeneration;
    const bool fault = refreshLiveCompare();  // a fault it just published is not covered by the bounce notice
    if (willWait)
    {
        observatoryView.onLiveCompareReturn();
        liveCompareStartAfterReturnUntil = nowSecs() + 10.0; afterTail = {};  // one waiting press at a time
        liveCompareStartAfterReturnKey = waitingPairKey();
        liveCompareStartAfterReturnTicket = ticket;
        liveCompareStartAfterReturnBlind = false;
        liveCompareStartAfterReturnCandidate = pre2;
        showToast ("Returning to normal, then A/B");
    }
    else if (result != hypha::live_compare::StartResult::started)
        showRefusal (result == hypha::live_compare::StartResult::comparisonBusy
            ? "End Record or the other comparison before A/B"
            : result == hypha::live_compare::StartResult::formatChanged
                ? "Audio format changed. Reopen A/B and confirm placement."
            : result == hypha::live_compare::StartResult::notReady
                ? "A/B not started. Open A/B again" : hypha::live_compare_ui::startFailure (result));
    else if (processorRef.candidateTrackMismatch()) showRefusal ("Track names differ. Check A/B placement");
    else if (! fault && processorRef.candidateCompareActive()  // said only for the A/B that just started and still runs
             && hypha::live_compare_ui::currentNamedAction (processorRef.liveCompareStatus(), generation, false)
             && processorRef.takeRealtimeBounceNotice()) showRefusal (hypha::live_compare_ui::realtimeBounceNotice);
}
#endif
