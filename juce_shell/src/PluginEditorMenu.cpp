#include "HyphaPairLabels.h"
#include "PluginEditor.h"
#include "HyphaKeepAvailability.h"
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
    const auto cands = processorRef.enumeratePreCandidatesForMenu();
    const auto claims = processorRef.enumeratePostPairClaims();
    const juce::String ownInstanceId = processorRef.instanceId();

    juce::StringArray labels;
    juce::Array<bool> labelEnabled;
    juce::Array<bool> labelChecked;
    const juce::String currentPreInstanceId = resolvedOwnPreInstanceId (
        ownInstanceId, processorRef.pairedPreInstanceId(), claims);
    for (const auto& c : cands)
    {
        const bool selected = currentPreInstanceId.isNotEmpty()
                           && c.instanceId == currentPreInstanceId;
        const bool inUse = claimedByOtherPost (c, ownInstanceId, claims);
        const auto shown = hypha::pair_labels::menuLabel (cands, c);
        labels.add ((inUse ? "In use by another POST: " : hypha::pair_labels::menuPrefix) + shown);
        labelEnabled.add (! inUse);
        labelChecked.add (selected && ! inUse);
    }

    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    const bool pairSelected = processorRef.pairStatus() != KIRIN_PAIR_STATUS_UNPAIRED;
    menu.addSectionHeader ("PRE connection");
    if (pairLocked)
        menu.addItem (2, "Stop playback to change connection", false, false);
    menu.addItem (11, "Unpair", ! pairLocked && pairSelected, false);
    if (cands.isEmpty())
        menu.addItem (3, "No available PRE", false, false); // explicit result of user action
    else
    {
        juce::PopupMenu connectionDetails;
        for (int i = 0; i < labels.size(); ++i)
        {
            menu.addItem (100 + i, labels[i], ! pairLocked && labelEnabled[i], labelChecked[i]);
            connectionDetails.addItem (2000 + i, labels[i] + " / ID " + cands[i].instanceId, false);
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
    menu.showMenuAsync (options, [safeThis, candidates = cands] (int result)
    {
        if (safeThis != nullptr)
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
            showToast (processorRef.licenseIsOs() ? "Connection request is no longer available"
                                                  : "Kirin OS is required for Work connection");
        return;
    }
    const auto display = processorRef.preDisplaySnapshot();
    const auto guide = processorRef.guidePresentationSnapshot();
    if (! guide.guideAvailable && display.primary.isEmpty() && display.detail.isEmpty())
    {
        showActionNotice ("No OS Guide from Kirin OS yet");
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
    if (observatoryView.feedback().isEmpty()) return;
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
    menu.addSectionHeader ("Status");
    menu.addItem (600, observatoryView.feedback(), false);
    for (const auto& line : statusStory()) menu.addItem (601, line, false); // the cause, then what to do
    menu.showMenuAsync (juce::PopupMenu::Options()
        .withTargetComponent (feedbackStrip.isVisible() ? static_cast<juce::Component*> (&feedbackStrip)
                                                        : &observatoryView.feedbackDetailsAnchor())
        .withDeletionCheck (*this).withMinimumWidth (juce::jlimit (300, 440, getWidth()))
        .withMaximumNumColumns (1).withStandardItemHeight (ui::pairMenuItemHeight),
        [] (int) {});
}

void KirinHyphaEditor::handleCandidateMenu (
    int result, const juce::Array<KirinHyphaProcessorBase::PreCandidate>& candidates)
{
    if (! hypha::keep_release::newStartsEnabled() && hypha::keep_release::isStartAction (result)) return;
    if (result == 4 && processorRef.pairStatus() == KIRIN_PAIR_STATUS_UNPAIRED)
    {
        showToast (hypha::pair_labels::choose);
        showCandidateMenu();
        return;
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if ((result == 1 || result == 4)
        && waitsForAbTail (hypha::output_owner::Activity::recordKeep, result == 1 ? hypha::live_compare_ui::AfterTail::keepAll
                                                                                 : hypha::live_compare_ui::AfterTail::keepPair))
        return;
   #endif
    if ((result == 1 || result == 4) && outputRefused (hypha::output_owner::Activity::recordKeep)) return;
    if (result == 1)
        requestKeepAll ({});
    else if (result == 2)
    {
        dropWaitingRequests();
        processorRef.stopAll();
    }
    else if (result == 4)
        requestKeepPair (false);
    else if (result == 5)
    {
        dropWaitingRequests(); // Stop also ends a Keep that waits for PRE
        processorRef.stopPair();
    }
    else if (result == 10)
    {
        auto& preference = hypha::HoverHelpPreference::shared();
        const bool enabled = ! preference.isEnabled();
        const bool persisted = preference.setEnabled (enabled);
        if (! enabled)
            tooltip.hideTip();
        if (! persisted)
            showToast ("Hover help changed for this session only");
    }
    else if (result == jungleModeMenuAction)
        requestJungleChoice (! observatoryView.jungleAppearanceEnabled());
    else if (result == 11)
    {
        if (processorRef.pairStatus() != KIRIN_PAIR_STATUS_UNPAIRED && processorRef.isPlaying() && processorRef.heartbeatLive())
        { showToast ("Stop playback to change connection"); return; }
        processorRef.clearPairCandidate(); automaticPairNotice = false;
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
                if (candidate.instanceId != processorRef.pairedPreInstanceId()) showToast ("Stop playback to change connection");
                return;
            }
            const juce::String name = candidate.hasName ? candidate.name : juce::String();
            if (processorRef.setPairCandidate (candidate.instanceId, name))
            {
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
                const juce::String notice = processorRef.drainKeepActionNotice();
                showToast (notice.isNotEmpty() ? notice : juce::String ("PRE no longer available"));
            }
        }
    }
}
