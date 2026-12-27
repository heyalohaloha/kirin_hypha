#include "PluginEditor.h"
#include "HyphaUnconfirmedTransportNotice.h"
#include "HyphaLanguage.h"
#include "HyphaComparisonNotices.h"
#include "HyphaBlindResultImage.h"
#include "HyphaLiveCompareRecoveryText.h"
#include "HyphaReferenceAuditionRecoveryText.h"
#include "HyphaLiveStartAfterReturn.h"

#if ! KIRIN_HYPHA_PRE_DISPLAY
using hypha::live_compare::BlindStage;
using hypha::live_compare::StartResult;

void KirinHyphaEditor::configureLiveBlind()
{
    liveBlindView.setPreferenceRounds (hypha::blind_image::preferenceRounds (liveBlindView.preferenceFile()));
    liveBlindView.setTrialMemory (processorRef.liveBlindTrialMemory()); // after the rounds of the next trial
    liveBlindView.onPreferenceRoundsChanged = [this] (int rounds)
    {
        if (!hypha::blind_image::preferRounds (liveBlindView.preferenceFile(), rounds))
            liveBlindView.setActionNotice ("Rounds setting could not be saved");
        else if (liveBlindView.actionNoticeShown() == "Rounds setting could not be saved")
            liveBlindView.setActionNotice ({});
    };
    observatoryView.onLocalBlind = [this] { openLiveBlind(); };
    scaleRoot.addChildComponent (liveBlindView);
    liveBlindView.onSelect = [this] (int source)
    {
        processorRef.selectLiveBlind (source);
        refreshLiveBlind();
    };
    liveBlindView.onEnd = [this]
    {
        processorRef.finishLiveCompare();
        refreshLiveBlind();
    };
    liveBlindView.onAlignOff = [this]
    {
        processorRef.setLiveCompareAutoAlign (false);
        refreshLiveBlind();
    };
    liveBlindView.onApprove = [this]
    {
        processorRef.approveLiveBlindMatch (liveBlindView.state().generation);
        refreshLiveBlind();
    };
    const auto stage = processorRef.liveBlindStatus().stage;
    liveBlindOpen = stage != BlindStage::idle && stage != BlindStage::finishing;
    liveBlindView.onPreferenceAnswer = [this] (int source, std::uint64_t generation, std::uint32_t epoch)
    { return processorRef.acceptLiveBlindPreference (source, generation, epoch); };
    liveBlindView.onPreferenceStatus = [this] { return processorRef.liveBlindStatus(); };
    liveBlindView.onResultOwner = [this] (std::uint64_t generation, std::uint32_t epoch)
    {
        processorRef.serviceLiveBlind(); // a PRE loss can arrive before the next editor timer tick
        const auto status = processorRef.liveBlindStatus();
        return status.stage == BlindStage::active && status.trial.revealed && !status.trial.invalidated
            && status.generation == generation && status.trial.epoch == epoch;
    };
    liveBlindView.onPreferenceNext = [this] (std::uint64_t generation, std::uint32_t epoch)
    {
        const bool next = processorRef.nextLiveBlindPreferenceRound (generation, epoch);
        refreshLiveBlind();
        return next;
    };
    liveBlindView.onReveal = [this]
    {
        const auto generation = liveBlindView.state().generation;
        const auto epoch = liveBlindView.state().trial.epoch;
        bool accepted = false;
        if (liveBlindView.preferenceTrial().planned() > 0)
            accepted = processorRef.revealLiveBlindPreference (generation, epoch);
        else
        {
            refreshLiveBlind(); // a new settled position can revoke a GUESS before the next editor timer
            if (liveBlindOpen && liveBlindView.state().generation == generation
                && liveBlindView.state().trial.epoch == epoch && liveBlindView.screen().revealEnabled)
                accepted = processorRef.revealLiveBlind();
        }
        refreshLiveBlind();
        const bool sameTrial = liveBlindOpen && liveBlindView.state().generation == generation
                            && liveBlindView.state().trial.epoch == epoch;
        if (hypha::blind_ui::showRevealRetry (sameTrial, accepted, liveBlindView.screen()))
            liveBlindView.setActionNotice (hypha::blind_ui::revealRetryNotice);
    };
}

void KirinHyphaEditor::openLiveBlind (std::optional<std::uint64_t> waitedTicket)
{
    if (localBlindOpen || liveBlindOpen) return;
    liveCompareStartAfterReturnCandidate.clear();
    afterTail = {};  // BLIND is the newer choice: a V, C or B waiting for the A/B tail is dropped
    const auto result = processorRef.beginLiveBlind (waitedTicket);
    if (result != StartResult::started)
    {
        refreshLiveCompare(); // acknowledge older transitions before this direct refusal
        if (waitedTicket && processorRef.restoreOrPairTicket() != *waitedTicket)
            return;  // restored or re-paired since the press: the press is dropped, not refused
        // INV-LC14: the same RETURN as LISTEN, then BLIND on this press.
        if (! waitedTicket && hypha::live_compare_ui::onStartPressed (result) == hypha::live_compare_ui::StartAfterReturn::returnFirst)
        {
            observatoryView.onLiveCompareReturn();
            liveCompareStartAfterReturnUntil = nowSecs() + 10.0; afterTail = {};  // one waiting press at a time
            liveCompareStartAfterReturnKey = waitingPairKey();
            liveCompareStartAfterReturnTicket = processorRef.restoreOrPairTicket();
            liveCompareStartAfterReturnBlind = true;
            showToast ("Returning POST to normal, then BLIND");
            return;
        }
        if (hypha::live_compare_ui::startNeedsPreChoice (result))
        {
            if (result == StartResult::preUnavailable) showRefusal (hypha::live_compare_ui::preUnavailableNotice());
            showCandidateMenu();
        }
        else showRefusal (processorRef.liveBlindStorageFailed() ? "Cannot write to folder. Check access."
                      : result == StartResult::returnPending ? "POST has not returned to normal yet. Confirm normal output before exporting."
                      : result == StartResult::returnRequired ? "Press RETURN first"
                      : result == StartResult::comparisonBusy ? hypha::comparison_ui::endThenRetry
                                                            : "BLIND NOT STARTED. PRESS BLIND AGAIN");
        return;
    }
    feedbackStrip.faults.resolved ({ hypha::fault::Id::write, hypha::fault::Operation::blind });
    liveCompareAuto = {}; // freeze the last explicit MATCH; AUTO never enters Blind
    liveBlindOpen = true;
    publishWatchWindow (isVisible() && (getPeer() == nullptr || isShowing()));
    juce::PopupMenu::dismissAllActiveMenus();
    // Isolate every measurement, tooltip and accessibility sibling BEFORE publishing an anonymous source.
    layoutLocalBlindProduct();
    refreshLiveBlind();
    if (liveBlindOpen && processorRef.takeRealtimeBounceNotice())
        showActionNotice (hypha::live_compare_ui::realtimeBounceNotice);  // on the Blind screen, which covers the footer
    if (liveBlindView.isShowing()) liveBlindView.grabKeyboardFocus();
}

void KirinHyphaEditor::refreshLiveBlind()
{
    if (!liveBlindOpen)
    {
        const auto stage = processorRef.liveBlindStatus().stage;
        if (stage == BlindStage::idle || stage == BlindStage::finishing) return;
        liveBlindOpen = true;
        publishWatchWindow (isVisible() && (getPeer() == nullptr || isShowing()));
        layoutLocalBlindProduct();
    }
    monitorLiveCompareOffset (processorRef.liveCompareStatus(), nowSecs());
    processorRef.serviceLiveBlind();
    const auto status = processorRef.liveCompareStatus();
    const auto blind = processorRef.liveBlindStatus();
    // END is accepted even without callbacks. Only the non-modal audio-return notice remains.
    if (blind.stage == BlindStage::idle || status.finishing)
    {
        liveBlindView.setState (blind, processorRef.isPlaying(), status.postActual);
        liveBlindOpen = false;
        liveCompareActiveSeen = false;
        layoutLocalBlindProduct();
        resized();
        refreshObservatory();
        if (processorRef.takeCandidateBlindReturned()) showRefusal ("BLIND did not start; A/B continues");
        return;
    }
    liveBlindView.setState (blind, processorRef.isPlaying(), status.postActual,
                           processorRef.liveContentTimingObservation().verifySamples);
    const auto gain = processorRef.liveBlindApprovedPreferenceGain (blind.generation, blind.trial.epoch);
    liveBlindView.setPreferenceApprovedGains (blind.generation, gain);
}

void KirinHyphaEditor::addLiveCompareMenu (juce::PopupMenu& menu, bool recordActive)
{
    const auto live = processorRef.liveCompareStatus();
    if (! processorRef.stereoWorkflowsSupported() || ! processorRef.liveCompareSupported())
    {
        // No comparison on this POST (INV-LC9): MENU still says why.
        menu.addSectionHeader ("PRE / POST");
        hypha::unavailable::addItem (menu, 40, "LISTEN", false, liveCompareEntryRefusal (false));
        return;
    }
    menu.addSectionHeader (processorRef.candidateCompareActive() ? "A / B" : "PRE / POST");
    // A/B opens on the same terms as LISTEN; the reason line under LISTEN says why both are greyed.
    if (! live.active) menu.addItem (45, "A/B", hypha::live_compare_ui::entryOffered (processorRef.liveCompareAdmission (false)));
    const auto recovery = hypha::live_compare_ui::candidateNamedPresentation (live,
        hypha::live_compare_ui::currentListenPresentation (live, processorRef.liveCompareAdmission (false), processorRef.referenceOutputSlot()),
        processorRef.candidateCompareActive(), processorRef.candidateHostInactive(), processorRef.candidateBypassed());
    const auto transportCopy = hypha::live_compare_ui::comparisonTransportCopy (
        recovery.action == hypha::live_compare_ui::RecoveryAction::play,
        hypha::live_compare_ui::observeComparisonTransport (processorRef));
    if (transportCopy.title) menu.addSectionHeader (hypha::i18n::tr (transportCopy.title));
    else if (*recovery.instruction != 0) menu.addSectionHeader (recovery.instruction);
    // A greyed entry carries its reason, unless the heading above already says it.
    const auto reasonFor = [&recovery] (const char* text) { return juce::String (text) == recovery.instruction ? "" : text; };
    if (! live.active)
        hypha::unavailable::addItem (menu, 40, "LISTEN", hypha::live_compare_ui::entryOffered (processorRef.liveCompareAdmission (false)),
                                     reasonFor (liveCompareEntryRefusal (false)));
    else
    {
        // MATCH on/off (INV-LC13): ticked while on; MATCH again and AUTO sit beside it.
        const bool matchOn = live.matched || live.matchHeld;
        menu.addItem (41, "MATCH", ! live.finishing, matchOn);
        if (matchOn || live.matchOff)
        {
            menu.addItem (46, "MATCH again", ! live.finishing);
            if (liveCompareAuto.on) menu.addItem (48, "Stop AUTO", ! live.finishing);
            else hypha::unavailable::addItem (menu, 47, processorRef.candidateCompareActive() ? "AUTO: follow B within 0.5 dB"
                : "AUTO: follow POST within 0.5 dB", ! live.finishing && matchOn && ! live.matchLimited,
                live.matchOff ? "AUTO needs MATCH on" : live.matchLimited ? "AUTO is off after a MATCH that reached the TP limit" : "");
        }
        menu.addItem (42, processorRef.candidateCompareActive() ? "A" : "PRE", ! live.finishing);
        menu.addItem (43, processorRef.candidateCompareActive() ? "B" : "POST", ! live.finishing);
    }
    const bool offerBlind = isPost && processorRef.localBlindProductSupported();
    if (offerBlind)
        hypha::unavailable::addItem (menu, 23, "BLIND",
            ! recordActive && hypha::live_compare_ui::entryOffered (processorRef.liveCompareAdmission (true)),
            reasonFor (recordActive ? "Finish Record before PRE / POST Blind" : liveCompareEntryRefusal (true)));
    if (offerBlind)
    {
        juce::PopupMenu preference;
        const bool canChange = liveBlindView.canChangePreferenceRounds();
        if (!canChange)
            preference.addSectionHeader (hypha::i18n::tr ("Round count is locked during preparation or after an answer or reveal."));
        preference.addItem (481, "1 round", canChange, liveBlindView.preferenceRounds() == 1);
        preference.addItem (485, "5 rounds", canChange, liveBlindView.preferenceRounds() == 5);
        preference.addItem (490, "10 rounds", canChange, liveBlindView.preferenceRounds() == 10);
        menu.addSubMenu (hypha::i18n::current() == hypha::i18n::Language::japanese
                             ? hypha::i18n::tr ("BLIND rounds") : juce::String ("ROUNDS"), preference);
    }
    if (! processorRef.candidateCompareActive())
    {
        juce::PopupMenu span;
        span.addSectionHeader ("LISTEN MATCH span: last 4 seconds or all played");
        if (live.active)
            span.addSectionHeader (hypha::i18n::tr ("End LISTEN before changing the match span."));
        span.addItem (498, "LAST 4 s", !live.active, !processorRef.wholeMatchPreferred());
        span.addItem (499, "ALL PLAYED", !live.active, processorRef.wholeMatchPreferred());
        menu.addSubMenu ("MATCH SPAN", span);
    }
    menu.addItem (44, processorRef.candidateCompareActive() ? "Align A automatically" : "Align PRE automatically", true, processorRef.liveCompareAutoAlign());
}

bool KirinHyphaEditor::handleLiveCompareMenu (int result)
{
    // 1.1.52 shows no PIN 4 S entry (Exact 4 S); its internals leave in a later release.
    if (result == 45) { showCandidateCompareMenu(); return true; }
    if (result == 46 || result == 47 || result == 48)
    {
        handleLiveCompareFollowChoice (result == 46 ? 1 : result == 48 ? 2 : 3);
        return true;
    }
    if (result == 481 || result == 485 || result == 490)
    {
        const int rounds = result == 485 ? 5 : result == 490 ? 10 : 1;
        // Recheck at dispatch: a vote may have landed while this menu was open.
        if (liveBlindView.setPreferenceRounds (rounds) && liveBlindView.onPreferenceRoundsChanged)
            liveBlindView.onPreferenceRoundsChanged (rounds);
        return true;
    }
    if (result == 498 || result == 499) { processorRef.setWholeMatchPreferred (result == 499); return true; }
    if (result < 40 || result > 44) return false;
    if (result == 44) processorRef.setLiveCompareAutoAlign (! processorRef.liveCompareAutoAlign());
    if (result == 40) requestListenStart();
    if (result == 41) requestListenMatch();
    if (result == 42 || result == 43) requestListenSelect (result == 42);
    return true;
}
#endif
