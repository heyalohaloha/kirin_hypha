#include "PluginEditor.h"
#include "HyphaOutputOwnershipText.h"
#include "HyphaComparisonNotices.h"
#include "HyphaLiveCompareActionResult.h"
#include "HyphaLiveCompareRecoveryText.h"
#include "HyphaLiveStartAfterReturn.h"

#if ! KIRIN_HYPHA_PRE_DISPLAY
using hypha::live_compare::StartResult;
const char* hypha::live_compare_ui::startFailure (StartResult result) noexcept
{
    switch (result)
    {
        case StartResult::started:
        case StartResult::notPost:           return "";
        case StartResult::comparisonBusy:    return hypha::comparison_ui::endThenRetry;
        case StartResult::returnPending:     return "Ended; POST back to normal within 0.5 s";
        case StartResult::returnRequired:    return "Press RETURN first";
        case StartResult::notReady:          return "LISTEN not started. Press LISTEN again";
        case StartResult::noPair:            return "Choose the PRE first";
        case StartResult::unsupportedLayout: return "Check POST setup and retry";
        case StartResult::preUnavailable:    return hypha::live_compare_ui::preUnavailableNotice();
        case StartResult::preMultiMono:      return "PRE is multi-mono: insert it as stereo";
        case StartResult::offlineRender:    return hypha::output_owner::refusalText (hypha::output_owner::Reason::offlineRender);
        case StartResult::formatChanged:     return "Audio format changed. Press LISTEN again.";
    }
    return "";
}

// Why LISTEN and A/B (blind: BLIND) cannot open now, or nothing when they can. An unsupported POST
// offers no footer entry (INV-LC9); MENU and the keys still say why.
const char* KirinHyphaEditor::liveCompareEntryRefusal (bool blind) const
{
    if (! processorRef.stereoWorkflowsSupported()) return "Use mono or stereo. Retry when ready.";
    if (const auto* why = processorRef.aaxPostMonoComparisonReason()) return why;
    if (! processorRef.liveCompareSupported()) return "Check POST setup and retry";
    const auto admission = processorRef.liveCompareAdmission (blind);
    if (hypha::live_compare_ui::entryOffered (admission)) return "";
    using hypha::output_owner::Activity;
    const char* owner = hypha::output_owner::refusalText (
        processorRef.outputDecision (blind ? Activity::liveBlind : Activity::liveCompare).reason);
    if (*owner != 0) return owner;
    const auto* failure = hypha::live_compare_ui::startFailure (admission);
    return *failure != 0 ? failure : "Check POST setup and retry";
}

void KirinHyphaEditor::requestListenStart ()
{
    matchChoicePopup.close();
    liveCompareStartAfterReturnCandidate.clear();
    afterTail = {};  // LISTEN is the newer choice: a V, C or B waiting for the A/B tail is dropped
    // INV-LC14: a press that waited starts with the ticket of its press; a new press takes the latest one.
    const auto waited = std::exchange (liveCompareStartPressed, std::nullopt);
    const auto pressTicket = waited.value_or (processorRef.restoreOrPairTicket());
    StartResult result = StartResult::notReady;
    std::uint64_t generation = 0;
    hypha::live_compare_ui::performAction (hypha::live_compare_ui::ActionFaultScope::duringAction,
        [this, &result, &generation, waited]
        {
            result = processorRef.startLiveCompare (waited, true); // on the side LISTEN last chose
            generation = processorRef.liveCompareStatus().sessionGeneration;
            liveCompareMatched = liveCompareLimited = liveCompareInterruptSeen = false;
            liveCompareActiveSeen = result == StartResult::started;
            liveCompareAuto = {};
            return result == StartResult::started ? hypha::live_compare_ui::ActionOutcome::success
                                                  : hypha::live_compare_ui::ActionOutcome::refusal;
        }, [this] { return refreshLiveCompare(); },
        [this, &generation]
        { return hypha::live_compare_ui::currentNamedAction (processorRef.liveCompareStatus(), generation, false); },
        [this, &result, waited, pressTicket]
        {
            using hypha::live_compare_ui::StartAfterReturn;
            if (waited && result != StartResult::started && processorRef.restoreOrPairTicket() != *waited)
                return;  // restored or re-paired since the press: the press is dropped, not refused
            if (! waited && result != StartResult::started
                && hypha::live_compare_ui::onStartPressed (result) == StartAfterReturn::returnFirst)
            {
                requestNormalLevelReturn();  // the same RETURN, then LISTEN on this press
                liveCompareStartAfterReturnUntil = nowSecs() + 10.0; afterTail = {};  // one waiting press at a time
                liveCompareStartAfterReturnKey = waitingPairKey();
                liveCompareStartAfterReturnTicket = pressTicket;
                liveCompareStartAfterReturnBlind = false;
                showToast ("Returning POST to normal, then LISTEN");
                return;
            }
            if (result != StartResult::started) showRefusal (hypha::live_compare_ui::startFailure (result));
            else if (processorRef.takeRealtimeBounceNotice()) showActionRefusal (hypha::live_compare_ui::realtimeBounceNotice);
            if (hypha::live_compare_ui::startNeedsPreChoice (result)) showCandidateMenu();
        });
}

void KirinHyphaEditor::requestListenSelect (bool pre)
{
    matchChoicePopup.close();
    processorRef.selectLiveComparePre (pre);
    liveCompareInterruptSeen = false;
    refreshLiveCompare();
}

// MATCH on/off (INV-LC13): with a MATCH in this LISTEN a press turns it off and the next press turns the
// same match on. MATCH again and AUTO stay in MENU and on the AUTO key. With no MATCH yet it measures.
// On never takes PRE over the ceiling: a capped boost is told as TP LIMIT, or as AUTO's ceiling line.
void KirinHyphaEditor::requestListenMatch ()
{
    matchChoicePopup.close();
    const auto status = processorRef.liveCompareStatus();
    if (! status.active || ! (status.matched || status.matchHeld || status.matchOff)) { matchLiveCompare(); return; }
    const auto turned = processorRef.setLiveCompareMatchOn (status.matchOff, liveCompareAuto.on);
    const bool capped = turned.turned && status.matchOff && turned.shortDb > 0.0;
    if (capped && liveCompareAuto.on)
    {
        liveCompareAuto.limit = hypha::live_compare::FollowLimit::ceiling;
        liveCompareAuto.shortDb = turned.shortDb;
        liveCompareAuto.peakDbtp = std::max (liveCompareAuto.peakDbtp, turned.peakDbtp);
    }
    refreshLiveCompare();
    const auto db = [] (double value)
    {
        const auto hundredths = juce::roundToInt (value * 100.0), magnitude = std::abs (hundredths);
        return hundredths == 0 ? juce::String ("0.00 dB") : (hundredths > 0 ? juce::String ("+") : juce::String::charToString (0x2212))
            + juce::String (magnitude / 100) + "." + juce::String (magnitude % 100).paddedLeft ('0', 2) + " dB";
    };
    showResult (! turned.needsFreshPeak && turned.turned, turned.needsFreshPeak ? juce::String ("Play the same passage through PRE and POST before restoring a positive MATCH gain.")
        : ! turned.turned ? juce::String ("MATCH failed; try again")
        : ! status.matchOff ? juce::String ("MATCH off: original levels")
        : capped && ! liveCompareAuto.on ? juce::String (processorRef.candidateCompareActive() ? "TP limit: A " : "TP limit: PRE ")
              + db (turned.gainDb) + ", need " + db (turned.gainDb + turned.shortDb)
        : juce::String ("MATCH on"));
}

void KirinHyphaEditor::requestListenEnd ()
{
    matchChoicePopup.close();
    liveCompareStartAfterReturnUntil = 0.0;
    processorRef.finishLiveCompare();
    liveCompareFinishingSeen = true;
    liveCompareMatched = false;
    liveCompareLimited = false;
    liveCompareActiveSeen = false;
    liveCompareAuto = {};
    refreshLiveCompare();
}

void KirinHyphaEditor::requestNormalLevelReturn ()
{
    if (returnReferenceLevelIfHeld()) { refreshLiveCompare(); return; }  // Reference が下げた A を戻す
    processorRef.returnLiveComparePostToNormal();
    liveCompareFinishingSeen = true;
    refreshLiveCompare();
}

void KirinHyphaEditor::requestListenAutoMenu()
{
    const auto status = processorRef.liveCompareStatus();
    if (! status.active || status.finishing) { showRefusal ("Start LISTEN first"); return; }
    if (! status.matched && ! status.matchHeld && ! status.matchOff) { showRefusal ("MATCH first"); return; }
    chooseLiveCompareFollow();
}
#endif
