#include "HyphaPairLabels.h"
#include "HyphaLanguage.h"
#include "PluginEditor.h"
#include "HyphaGuideInformationFacts.h"
#include "HyphaSurfacePresentation.h"
#include <algorithm>
namespace
{
    namespace ui = hypha::ui_contract;
    using hypha::pair_labels::claimedByOtherPost;

    juce::String resolvedOwnPreInstanceId (
        const juce::String& ownInstanceId,
        const juce::String& latchedPreInstanceId,
        const juce::Array<KirinHyphaProcessorBase::PostPairClaim>& claims)
    {
        for (const auto& claim : claims)
            if (claim.instanceId == ownInstanceId && claim.hasPairedPreInstanceId)
                return claim.pairedPreInstanceId;
        return latchedPreInstanceId;
    }

}

KirinHyphaEditor::PairMenuLookAndFeel& KirinHyphaEditor::pairMenuLookAndFeel()
{
    return hypha::kirin_popup::appearance();
}

void KirinHyphaEditor::showCandidateMenu()
{
    processorRef.refreshLicenseForUserAction();
    // Built on click; every live PRE remains independently selectable by exact identity.
    const bool playing = processorRef.isPlaying(); // W-280: pair change locked during playback
    // B-115: lock only when playing AND live (processBlock running). A frozen `playing` with a
    // stalled heartbeat does not lock (false-release prevention; signal_state is silence-conflated).
    const bool pairLocked = playing && processorRef.heartbeatLive()
        && processorRef.pairStatus() != KIRIN_PAIR_STATUS_UNPAIRED;
    const auto ticket = processorRef.restoreOrPairTicket(); // bind the candidate snapshot, not a later menu epoch
    bool preComplete = false, claimsComplete = false;
    const auto cands = processorRef.enumeratePreCandidatesForMenu (&preComplete);
    const auto claims = processorRef.enumeratePostPairClaims (&claimsComplete);
    const bool choicesComplete = preComplete && claimsComplete;
    const juce::String ownInstanceId = processorRef.instanceId();

    juce::StringArray labels, details;
    juce::Array<bool> labelEnabled;
    juce::Array<bool> labelChecked;
    const juce::String currentPreInstanceId = resolvedOwnPreInstanceId (
        ownInstanceId, processorRef.pairedPreInstanceId(), claims);
    const hypha::pair_labels::MenuLabelIndex labelIndex (cands);
    const hypha::pair_labels::ClaimIndex claimIndex (ownInstanceId, claims);
    for (const auto& c : cands)
    {
        const bool selected = currentPreInstanceId.isNotEmpty()
                           && c.instanceId == currentPreInstanceId;
        const bool inUse = claimIndex.claimed(c);
        juce::String fullDetails;
        const juce::String prefix = inUse ? juce::String ("In use by another POST: ")
            : choicesComplete ? juce::String (hypha::pair_labels::menuPrefix)
                              : hypha::i18n::tr ("Availability unconfirmed: ");
        const auto shown = labelIndex.label (c, false, &fullDetails);
        labels.add (prefix + shown);
        details.add (prefix + fullDetails);
        labelEnabled.add (choicesComplete && ! inUse);
        labelChecked.add (choicesComplete && selected && ! inUse);
    }

    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    const bool pairSelected = processorRef.pairStatus() != KIRIN_PAIR_STATUS_UNPAIRED;
    menu.addSectionHeader ("PRE connection");
    if (! choicesComplete)
        menu.addSectionHeader (hypha::i18n::tr ("Incomplete PRE list. Reopen the list to check connections."));
    if (choicesComplete && isPost && processorRef.pairStatus() != KIRIN_PAIR_STATUS_PAIRED && ! informationBlockedByBlind())
    {
        if (processorRef.restoredPairNeedsChoice())
            menu.addSectionHeader (hypha::i18n::tr ("Choose PRE for this restored project or preset."));
        else if (! pairSelected && ! cands.isEmpty() && ! pairLocked)
        {
            menu.addSectionHeader (hypha::i18n::tr ("Put PRE before processing and POST after it."));
            menu.addSectionHeader (hypha::i18n::tr ("Choose the PRE on that track below."));
        }
    }
    if (pairLocked)
        menu.addItem (2, "Stop playback to change connection", false, false);
    menu.addItem (11, "Unpair", ! pairLocked && pairSelected, false);
    if (cands.isEmpty())
    {
        if (choicesComplete) menu.addItem (3, "No available PRE", false, false);
        if (choicesComplete && isPost && ! informationBlockedByBlind())
            menu.addSectionHeader (hypha::i18n::tr (hypha::pair_labels::emptyMenuNextStep (
                observatoryView.autoPresented() || observatoryView.measureResponsePresented())));
    }
    else
    {
        juce::PopupMenu connectionDetails;
        if (choicesComplete && labelEnabled.contains (false) && ! informationBlockedByBlind())
            menu.addSectionHeader (hypha::i18n::tr (hypha::pair_labels::occupiedNextStep));
        if (auto* hint = hypha::pair_labels::locationHint (cands))
            menu.addSectionHeader (hypha::i18n::tr (hint));
        for (int i = 0; i < labels.size(); ++i)
        {
            menu.addItem (100 + i, labels[i], ! pairLocked && labelEnabled[i], labelChecked[i]);
            connectionDetails.addItem (2000 + i, details[i], false);
            if (! informationBlockedByBlind())
                if (const auto* missing = hypha::pair_labels::locationDetail (
                        cands[i].hostName.trim().isNotEmpty(), cands[i].chainPosition))
                    connectionDetails.addItem (3000 + i, hypha::i18n::tr (missing), false);
        }
        menu.addSubMenu ("Connection details", connectionDetails);
    }

    auto* anchor = static_cast<juce::Component*> (&pairDropdown);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (localBlindOpen) anchor = &localBlindView.repairAnchor();
   #endif
    const auto options = juce::PopupMenu::Options()
                             .withTargetComponent (anchor)
                             .withDeletionCheck (*this)
                             .withMinimumWidth (ui::pairMenuMinimumWidth)
                             .withMaximumNumColumns (ui::pairMenuMaximumColumns)
                             .withStandardItemHeight (ui::pairMenuItemHeight);
    juce::Component::SafePointer<KirinHyphaEditor> safeThis (this);
    menu.showMenuAsync (options, [safeThis, candidates = cands, choicesComplete, ticket] (int result)
    {
        if (safeThis == nullptr) return;
        if (! choicesComplete && result >= 100 && result < 100 + candidates.size()) return;
        if (hypha::pair_labels::isPairMenuChange (result, candidates.size())
            && ticket != safeThis->processorRef.restoreOrPairTicket())
        {
            if (! safeThis->informationBlockedByBlind())
                safeThis->showRefusal ("The PRE pair changed. Open the PRE list again.");
            return;
        }
        safeThis->handleCandidateMenu (result, candidates);
    });
}

void KirinHyphaEditor::applyMeterContextChoice (hypha::meter_context::MeterContext context)
{
    if (processorRef.meterContextPreference() == context) return;
    const auto scale = hypha::meter_context::initialScaleFor (context);
    observatoryView.setMeterContext (context);
    observatoryView.setScaleMode (scale);
    processorRef.setMeterContextPreference (context);
    processorRef.setScaleModePreference (scale);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    localBlindView.setMeterContext (context);
    leaveDrumOutsideTrack();
    updateTimePageNavigation();
    if (localBlindOpen) refreshLocalBlindProduct();
   #endif
}

void KirinHyphaEditor::showDomainMenu()
{
    const auto role = isPost ? hypha::observatory::Role::post
                             : hypha::observatory::Role::pre;
    constexpr auto domains = hypha::surface_presentation::measurementDomains;
    constexpr auto labels = hypha::surface_presentation::measurementLabels;
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    menu.addSectionHeader ("Observation view");
    bool greyed = false;
    for (size_t index = 0; index < domains.size(); ++index)
    {
        const bool surroundDomain = domains[index] == hypha::observatory::Domain::level
                                 || domains[index] == hypha::observatory::Domain::time;
        const bool allowed = hypha::observatory::domainCapabilities (role).allows (domains[index])
                          && (! processorRef.surroundMeasurementOnly() || surroundDomain);
        greyed = greyed || ! allowed;
        menu.addItem (300 + (int) index, labels[index], allowed, observatoryDomain == domains[index]);
    }
    if (greyed) menu.addItem (-1, isPost ? "Mono / stereo only" : "Available in POST", false); // why the greyed views
    const auto options = juce::PopupMenu::Options()
        .withTargetComponent (&observatoryView.domainMenuAnchor())
        .withDeletionCheck (*this).withMinimumWidth (220).withMaximumNumColumns (1)
        .withStandardItemHeight (ui::pairMenuItemHeight);
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    menu.showMenuAsync (options, [safe] (int result)
    {
        constexpr auto choices = hypha::surface_presentation::measurementDomains;
        if (safe == nullptr || result < 300 || static_cast<size_t> (result - 300) >= choices.size()) return;
        safe->requestObservatoryDomain (choices[static_cast<size_t> (result - 300)]);
    });
}

void KirinHyphaEditor::showTimeRangeMenu()
{
    using Range = hypha::observatory::TimeRange;
    const std::array<Range, 5> ranges { Range::seconds30, Range::minutes2, Range::minutes10,
                                      Range::hours2, Range::hours24 };
    const std::array<const char*, 5> labels { "30 seconds", "2 minutes", "10 minutes", "2 hours", "24 hours" };
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    for (size_t i = 0; i < ranges.size(); ++i)
        menu.addItem (static_cast<int> (i + 1), labels[i], true,
                      observatoryView.selectedTimeRange() == ranges[i]);
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options()
        .withTargetComponent (&observatoryView.timeRangeMenuAnchor()).withDeletionCheck (*this),
        [safe, ranges] (int choice)
        {
            if (safe != nullptr && choice >= 1 && choice <= static_cast<int> (ranges.size())
                && safe->observatoryView.onTimeRangeChange)
                safe->observatoryView.onTimeRangeChange (ranges[static_cast<size_t> (choice - 1)]);
        });
}

void KirinHyphaEditor::showSizeMenu()
{
    tooltip.hideTip();
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    menu.addSectionHeader ("Editor size");
    // The five layouts, then the magnified steps this display holds on whole device pixels.
    std::vector<hypha::observatory::SizePreset> choices (hypha::observatory::sizePresets.begin(),
                                                        hypha::observatory::sizePresets.end());
    for (int index = 0;; ++index)
    {
        const auto step = hypha::observatory::magnifiedStep (sizeConstrainer.getDisplayScale(), index);
        if (step.width == 0 || step.width > sizeConstrainer.getMaximumWidth())
            break;
        choices.push_back ({ step.width, step.height, hypha::observatory::Density::inspection, "" });
    }
    for (size_t index = 0; index < choices.size(); ++index)
    {
        const auto& preset = choices[index];
        const auto label = juce::String (juce::roundToInt (preset.width * 100.0 / 300.0)) + "%   "
                         + juce::String (preset.width) + juce::String::fromUTF8 ("×")
                         + juce::String (preset.height);
        menu.addItem (400 + (int) index, label, preset.width <= sizeConstrainer.getMaximumWidth(),
                      getWidth() == preset.width && getHeight() == preset.height);
    }
    if (std::any_of (choices.begin(), choices.end(),
                     [this] (const auto& preset) { return preset.width > sizeConstrainer.getMaximumWidth(); }))
        menu.addItem (-1, "Greyed sizes are larger than this display", false);
    const auto options = juce::PopupMenu::Options()
        .withTargetComponent (&observatoryView.sizeMenuAnchor())
        .withDeletionCheck (*this).withMinimumWidth (240).withMaximumNumColumns (1)
        .withStandardItemHeight (ui::pairMenuItemHeight);
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    menu.showMenuAsync (options, [safe, choices] (int result)
    {
        if (safe == nullptr || result < 400 || result >= 400 + (int) choices.size()) return;
        const auto preset = choices[(size_t) (result - 400)];
        juce::PopupMenu::dismissAllActiveMenus();
        juce::MessageManager::callAsync ([safe, preset]
        {
            if (safe != nullptr
                && (safe->getWidth() != preset.width || safe->getHeight() != preset.height)
                && safe->observatoryView.onSizeChange)
                safe->observatoryView.onSizeChange (preset);
        });
    });
}

void KirinHyphaEditor::showGuideInformationMenu()
{
    // The visible guide rail owns both actions. A separate overlaid CONNECT
    // button can retain empty bounds when a request arrives after layout.
    if (processorRef.pendingPreDisplayConnection().validAt (juce::Time::currentTimeMillis()))
    {
        if (! processorRef.acceptPreDisplayConnection())
            showRefusal (processorRef.licenseIsOs() ? "Connection request is no longer available\nConnect from Kirin OS"
                                                  : "Kirin OS is required for Work connection");
        return;
    }
    const auto display = processorRef.preDisplaySnapshot();
    const auto guide = processorRef.guidePresentationSnapshot();
    if (! guide.guideAvailable && display.primary.isEmpty() && display.detail.isEmpty())
    {
        showActionNotice ("No Guide received from Kirin OS. Check Guide in Kirin OS.");
        return;
    }
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    const auto heading = guide.payloadKind == "masking" ? "MASKING / OS GUIDE"
                       : guide.payloadKind == "inspect" ? "INSPECT / OS GUIDE" : "OS GUIDE";
    menu.addSectionHeader (heading);
    int item = 500;
    for (const auto& fact : hypha::guide_information::facts (display, guide))
        menu.addItem (item++, fact, false);
    const auto options = juce::PopupMenu::Options()
        .withTargetComponent (&observatoryView.guideDetailsAnchor())
        .withDeletionCheck (*this).withMinimumWidth (juce::jlimit (300, 440, getWidth()))
        .withMaximumNumColumns (1).withStandardItemHeight (ui::pairMenuItemHeight);
    menu.showMenuAsync (options, [] (int) {});
}

void KirinHyphaEditor::showFeedbackInformationMenu()
{
    const auto id = feedbackStrip.faultReported(); // a card keeps its text to itself; a page tells its own
    if (id == hypha::fault::Id::none && observatoryView.feedback().isEmpty()) return;
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    menu.addSectionHeader ("Status");
    if (const auto* item = hypha::fault::find (id))
    {
        menu.addItem (600, item->code, false);
        menu.addItem (602, "Copy diagnostic code");
        menu.addItem (603, "Save diagnostic code");
    }
    else menu.addItem (600, observatoryView.feedback(), false);
    for (const auto& line : statusStory()) menu.addItem (601, line, false); // the cause, then what to do
    menu.showMenuAsync (juce::PopupMenu::Options()
        .withTargetComponent (feedbackStrip.isVisible() ? static_cast<juce::Component*> (&feedbackStrip)
                                                        : &observatoryView.feedbackDetailsAnchor())
        .withDeletionCheck (*this).withMinimumWidth (juce::jlimit (300, 440, getWidth()))
        .withMaximumNumColumns (1).withStandardItemHeight (ui::pairMenuItemHeight),
        [safe = juce::Component::SafePointer<KirinHyphaEditor> (this), id] (int selected)
        {
            if (! safe || safe->informationBlockedByBlind()) return;
            if (const auto* item = hypha::fault::find (id))
            {
                if (selected == 602) juce::SystemClipboard::copyTextToClipboard (item->code);
                if (selected == 603) safe->saveDiagnosticCode (id);
            }
        });
}

void KirinHyphaEditor::handleCandidateMenu (
    int result, const juce::Array<KirinHyphaProcessorBase::PreCandidate>& candidates)
{
    if (result == 2)
    {
        dropWaitingRequests();
        processorRef.stopAll();
    }
    else if (result == 5)
    {
        dropWaitingRequests();
        processorRef.stopPair();
    }
    else if (result == 10)
    {
        auto& preference = hypha::HoverHelpPreference::shared();
        const bool enabled = ! preference.isEnabled();
        pendingHoverHelpWrite = preference.setEnabledDeferred(enabled);
        if (! enabled)
            tooltip.hideTip();
    }
    else if (result == jungleModeMenuAction)
        requestJungleChoice (! observatoryView.jungleAppearanceEnabled());
    else if (result == 11)
    {
        if (processorRef.pairStatus() != KIRIN_PAIR_STATUS_UNPAIRED && processorRef.isPlaying() && processorRef.heartbeatLive())
        { showRefusal ("Stop playback to change connection"); return; }
        processorRef.clearPairCandidate(); automaticPairNotice = false;
        processorRef.dismissRestoredPairChoice();
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        spectrumView.clearSnapshot();
        perceptualView.clearSnapshot();
        absoluteView.clearSnapshot();
       #endif
        nameField.setModelName (processorRef.pairDisplayName());
    }
    else if (result >= 100)
    {
        const int idx = result - 100;
        if (idx >= 0 && idx < candidates.size())
        {
            const auto candidate = candidates.getReference (idx);
            if (processorRef.pairStatus() != KIRIN_PAIR_STATUS_UNPAIRED
                && processorRef.isPlaying() && processorRef.heartbeatLive())
            {
                if (candidate.instanceId != processorRef.pairedPreInstanceId()) showRefusal ("Stop playback to change connection");
                return;
            }
            // The menu was built earlier. A vanished or already claimed row must not
            // invalidate the current live pair merely by being clicked. The actual
            // transaction still verifies identity and claims after this precheck.
            bool preComplete = false, claimsComplete = false;
            const auto current = processorRef.enumeratePreCandidates (&preComplete);
            const auto claims = processorRef.enumeratePostPairClaims (&claimsComplete);
            const auto chosen = std::find_if (current.begin(), current.end(), [&] (const auto& item) {
                return item.instanceId == candidate.instanceId;
            });
            if (! preComplete || candidate.instanceId.isEmpty() || chosen == current.end()
                || ! claimsComplete || claimedByOtherPost (*chosen, processorRef.instanceId(), claims))
            {
                if (processorRef.pairStatus() == KIRIN_PAIR_STATUS_UNPAIRED)
                    processorRef.noteFailedManualPair (candidate.instanceId);
                showRefusal ("PRE is no longer available. Open the PRE list again.");
                return;
            }
            const juce::String name = chosen->hasName ? chosen->name : juce::String();
            if (processorRef.setPairCandidate (chosen->instanceId, name))
            {
                // Candidate registration does not guarantee that its connection succeeded.
                automaticPairNotice = false; comparisonActionAwaitingResult = true;
                comparisonActionAfterGeneration = comparisonObservedGeneration;
               #if ! KIRIN_HYPHA_PRE_DISPLAY
                spectrumView.clearSnapshot();
                perceptualView.clearSnapshot();
                absoluteView.clearSnapshot();
               #endif
                nameField.setModelName (processorRef.pairDisplayName());
            }
            else
            {
                const juce::String notice = processorRef.drainPairActionNotice();
                showRefusal (notice.isNotEmpty() ? notice : juce::String ("PRE not found. Choose another PRE"));
            }
        }
    }
}
