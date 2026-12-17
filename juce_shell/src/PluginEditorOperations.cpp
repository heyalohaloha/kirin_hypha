#include "PluginEditor.h"
#include "HyphaFeedbackLink.h"
#include "HyphaKeepAvailability.h"
#include "HyphaLanguage.h"
#include "HyphaMeterMaterialPreference.h"
#include "HyphaMeterMaterialMenu.h"

namespace
{
    constexpr int measureSaveOverflowAction = 25, measureAbPinAAction = 26,
                  measureAbPinBAction = 27, measureAbCompareAction = 28,
                  compareQuickGuideAction = 29;
    enum class MenuRoute { ordinary, save, ab, language, signal, qualification, none };
    struct MenuRange { int first, last; MenuRoute route; };

    template <size_t N>
    constexpr bool disjointMenuRanges (const MenuRange (&ranges)[N])
    {
        for (size_t i = 0; i < N; ++i)
            if (ranges[i].first <= 0 || ranges[i].last < ranges[i].first
                || (i && ranges[i - 1].last >= ranges[i].first)) return false;
        return true;
    }

    juce::String allKeepMenuLabel (int nReady)
    {
        return juce::String ("All Keep: ") + juce::String (nReady) + " ready POST"
             + (nReady == 1 ? "" : "s");
    }

}

void KirinHyphaEditor::requestSignal (hypha::signal_measure::NativeCallback::UserAction action,
                                      std::uint64_t generation, std::uint64_t modeRevision)
{
    using Action = hypha::signal_measure::NativeCallback::UserAction;
    if (action == Action::start
        && (! isVisible() || (getPeer() != nullptr && ! isShowing())
            || ! observatoryView.measureResponsePresented()
           #if defined (KIRIN_HYPHA_U07Q)
            || observatoryView.hasSelectedPlan()
           #else
            || ! observatoryView.hasSelectedPlan()
           #endif
            || observatoryView.measureFileModeGeneration() != modeRevision || informationBlockedByBlind()))
        return;
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (action == Action::start)
    {
        if (! observatoryView.requestProductStart (false, generation, modeRevision))
            showActionNotice (hypha::i18n::tr ("SIGNAL request not accepted"));
        return;
    }
   #endif
    if (! processorRef.handleSignalUserAction (action, generation))
        showActionNotice (hypha::i18n::tr ("SIGNAL request not accepted"));
    else if (action == Action::stop)
        showActionNotice (hypha::i18n::tr ("SIGNAL stop requested"));
    else if (action == Action::releaseQuietTail)
        showActionNotice (hypha::i18n::tr ("Waiting for the quiet tail to clear"));
}

void KirinHyphaEditor::showOperationsMenu()
{
    processorRef.refreshLicenseForUserAction();
    const auto options = hypha::kirin_popup::options (observatoryView.operationsMenuAnchor(), *this, getWidth());
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    const auto saveResult = observatoryView.measureFileOverflowToken();
    const auto saveModeGeneration = observatoryView.measureFileModeGeneration();
    const auto abOffer = observatoryView.measureAbMenuOffer();
    const auto signalGeneration = processorRef.signalUserGeneration();
    operationsMenu().showMenuAsync (options, [safe, saveResult, saveModeGeneration, abOffer, signalGeneration] (int result)
    {
        if (safe == nullptr) return;
        // Positive leaf IDs only. Disabled descriptions (-1), cancellation
        // (0) and unassigned IDs must never enter an audio command.
        static constexpr MenuRange ranges[] {
            { 1, 5, MenuRoute::ordinary },                 // KEEP
            { 10, jungleModeMenuAction, MenuRoute::ordinary },
            { 20, 24, MenuRoute::ordinary },               // reset, capture, note, blind, keys
            { measureSaveOverflowAction, measureSaveOverflowAction, MenuRoute::save },
            { measureAbPinAAction, measureAbCompareAction, MenuRoute::ab },
            { compareQuickGuideAction, compareQuickGuideAction, MenuRoute::ordinary },
            { languageEnglishAction, languageJapaneseAction, MenuRoute::language },
            { hypha::meter_material::glassAction, hypha::meter_material::ivoryAction, MenuRoute::ordinary },
            { 40, 47, MenuRoute::ordinary },               // LISTEN
            { signalStartAction, signalReleaseAction, MenuRoute::signal },
            { 481, 490, MenuRoute::ordinary },             // rounds
            { 498, 499, MenuRoute::ordinary },             // span
            { 700, 704, MenuRoute::qualification },        // 705 is display only
            { hypha::display_settings::firstAction,
              hypha::display_settings::firstAction + hypha::display_settings::fieldCount * 10 - 1, MenuRoute::ordinary },
            { hypha::feedback_link::menuAction, hypha::feedback_link::menuAction, MenuRoute::ordinary },
            { osTrialMenuFirst, osTrialMenuFirst + static_cast<int> (OsTrialMenuPlace::count) - 1, MenuRoute::ordinary }
        };
        static_assert (disjointMenuRanges (ranges), "overlapping operations menu IDs");
        static_assert (languageJapaneseAction == languageEnglishAction + 1);
        static_assert (signalStopAction == signalStartAction + 1 && signalReleaseAction == signalStopAction + 1);
        static_assert (measureAbPinBAction == measureAbPinAAction + 1 && measureAbCompareAction == measureAbPinBAction + 1);
        auto route = MenuRoute::none;
        for (const auto& range : ranges)
            if (result >= range.first && result <= range.last) { route = range.route; break; }
        if (route == MenuRoute::none) return;
        if (route == MenuRoute::language)
        {
            safe->handleOperationsMenu (result); // keep the Blind guard
            return;
        }
   #if defined (KIRIN_HYPHA_U07Q)
        if (route == MenuRoute::qualification)
        {
            safe->showActionNotice (safe->processorRef.qualification.action (safe->processorRef, result));
            return;
        }
   #endif
        if (route == MenuRoute::signal)
        {
            using Action = hypha::signal_measure::NativeCallback::UserAction;
            const auto action = result == signalStartAction ? Action::start
                              : result == signalStopAction ? Action::stop : Action::releaseQuietTail;
            safe->requestSignal (action, signalGeneration, saveModeGeneration);
            return;
        }
        if (route == MenuRoute::save)
        {
            // The same result token can reappear after switching away and
            // back. Do not let the old menu authorize a new save chooser.
            if (saveResult != 0 && safe->observatoryView.measureFileModeGeneration() == saveModeGeneration)
                safe->chooseMeasureResultFile (saveResult);
            return;
        }
        if (route == MenuRoute::ab)
        {
            if (! safe->informationBlockedByBlind())
            {
                const auto slot = static_cast<std::uint8_t> (result == measureAbPinAAction ? KIRIN_MEASURE_AB_SLOT_A
                    : result == measureAbPinBAction ? KIRIN_MEASURE_AB_SLOT_B : 0);
                safe->observatoryView.selectMeasureAbFromMenu (abOffer, slot);
            }
            return;
        }
        if (route == MenuRoute::ordinary) safe->handleOperationsMenu (result);
    });
}

// MENU as it stands now, every level (built apart from showing it, so a test reads what is offered).
juce::PopupMenu KirinHyphaEditor::operationsMenu()
{
    const bool recording = processorRef.isRecording();
    const bool keepActive = recording || keepPreWaitSince > 0.0  // a Keep waiting for PRE offers Stop
        || processorRef.keepPhase() != (int) KIRIN_KEEP_PHASE_IDLE;
    const bool osOwned = processorRef.licenseIsOs();
    const bool stereoWorkflows = processorRef.stereoWorkflowsSupported();
    const int nReady = processorRef.keepReadyCount();
    juce::PopupMenu menu;
    menu.setLookAndFeel (&pairMenuLookAndFeel());
   #if defined (KIRIN_HYPHA_U07Q)
    menu.addSectionHeader ("KIRIN_U07Q_ONLY_v1 / NOT FOR DISTRIBUTION");
    menu.addItem (705, processorRef.qualification.status(), false);
    if (isPost)
    {
        menu.addItem (703, "Save passive settings / reset series");
        menu.addItem (704, "Prepare next SIGNAL take");
    }
    else
    {
        menu.addItem (700, "Use as source PRE");
        menu.addItem (701, "Passive A after PRE");
        menu.addItem (702, "Passive B after POST");
    }
   #endif

    if (isPost && stereoWorkflows && (keepActive || hypha::keep_release::newStartsEnabled()))
    {
        menu.addSectionHeader ("Keep");
        if (keepActive)
        {
            menu.addItem (5, "Stop selected pair");
            menu.addItem (2, "All Stop: active POSTs");
        }
        else
        {
            menu.addItem (4, osOwned ? "Keep selected pair" : "Keep selected pair: Kirin OS required", osOwned);
            addOsTrialMenuItem (menu, osOwned, OsTrialMenuPlace::selectedKeep);
            menu.addItem (1, osOwned ? allKeepMenuLabel (nReady)
                                     : "All Keep: Kirin OS required",
                          osOwned && nReady >= 1);
            addOsTrialMenuItem (menu, osOwned, OsTrialMenuPlace::allKeep);
        }
        menu.addSeparator();
    }
    else if (isPost && ! stereoWorkflows)
    {
        if (hypha::keep_release::newStartsEnabled())
        {
            menu.addSectionHeader ("Keep");
            menu.addItem (3, "Record / Keep: mono / stereo only", false, false);
            menu.addSeparator();
        }
    }
    menu.addSectionHeader ("Measurement");
    menu.addItem (20, "Reset Meter Session");
    if (isPost && observatoryView.measureResponsePresented()
       #if defined (KIRIN_HYPHA_U07Q)
        && ! observatoryView.hasSelectedPlan()
       #endif
        && ! informationBlockedByBlind())
    {
        const bool ready = processorRef.signalUserCanStart()
           #if ! defined (KIRIN_HYPHA_U07Q)
            && observatoryView.canRequestProductStart (false, processorRef.signalUserGeneration(),
                                                       observatoryView.measureFileModeGeneration())
           #endif
            ;
        menu.addItem (signalStartAction, hypha::i18n::tr (ready ? "Start SIGNAL measurement"
                                                              : "SIGNAL measurement is not ready"), ready);
    }
    if (isPost && processorRef.signalUserGeneration() != 0)
    {
        // Stop does not depend on the editor still displaying the measurement.
        menu.addItem (signalStopAction, hypha::i18n::tr ("Stop SIGNAL measurement"));
        menu.addItem (signalReleaseAction, hypha::i18n::tr ("Release SIGNAL output after quiet"));
    }
    if (isPost)
    {
        if (recording && stereoWorkflows)
        {
            menu.addItem (22, osOwned ? "Add NOTE at current position" : "Add NOTE: Kirin OS required", osOwned);
            addOsTrialMenuItem (menu, osOwned, OsTrialMenuPlace::note);
        }
        if (! informationBlockedByBlind())
        {
            if (observatoryView.measureFileOverflowToken() != 0)
                menu.addItem (measureSaveOverflowAction, "Save result");
            const auto abOffer = observatoryView.measureAbMenuOffer();
            if (abOffer.pin)
            {
                menu.addItem (measureAbPinAAction, hypha::i18n::tr ("Keep this result as A"));
                menu.addItem (measureAbPinBAction, hypha::i18n::tr ("Keep this result as B"));
            }
            if (abOffer.compare)
                menu.addItem (measureAbCompareAction, hypha::i18n::tr ("Show A | B comparison"), true, abOffer.selected);
        }
        if (observatoryDomain != hypha::observatory::Domain::reference)
            menu.addItem (21, "Save measurement image");
        else
            menu.addItem (21, "Save measurement image: not on REFERENCE", false);
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        addLiveCompareMenu (menu, keepActive);
       #endif
    }
    menu.addSeparator();
    menu.addSectionHeader ("Display");
    hypha::meter_material::addMenu (menu, hypha::MeterMaterialPreference::shared().material());
    hypha::display_settings::addMenu (menu, processorRef.displaySettings.get(), isPost);
    if (stereoWorkflows)
    {
        menu.addItem (11, "Show Hybrid VU while recording", true,
                      processorRef.hybridVuOnRecordPreference());
        if (observatoryView.hybridVuShownByRecording())
            menu.addItem (12, "Show selected view for this recording");
    }
    menu.addItem (10, "Show hover help", true,
                  hypha::HoverHelpPreference::shared().isEnabled());
    menu.addItem (24, "KEYS");
    if (isPost && stereoWorkflows && ! informationBlockedByBlind())
        menu.addItem (compareQuickGuideAction, hypha::i18n::tr ("Quick guide: compare PRE and POST"));
    addLanguageMenu (menu);
    if (appearanceSnapshot.activationSeen)
        menu.addItem (jungleModeMenuAction, "Jungle Mode", true,
                      observatoryView.jungleAppearanceEnabled());
    if (hypha::feedback_link::available (informationBlockedByBlind()))
        menu.addItem (hypha::feedback_link::menuAction, hypha::feedback_link::menuLabel);
    return menu;
}

void KirinHyphaEditor::handleOperationsMenu (int result)
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (liveBlindOpen || localBlindOpen) return;
   #endif
    if (handleLanguageMenu (result)) return;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (handleLiveCompareMenu (result)) return;
   #endif
    if (result == hypha::feedback_link::menuAction)
    {
        openProductFeedback();
        return;
    }
    if (handleOsTrialMenu (result)) return;
    if (const auto material = hypha::meter_material::menuChoice (result))
    {
        const auto persisted = hypha::MeterMaterialPreference::shared().setMaterial (*material);
        observatoryView.setMeterMaterial (*material);
        if (! persisted) showToast ("Meter finish changed for this session only");
        return;
    }
    auto display = processorRef.displaySettings.get();
    if (hypha::display_settings::choose (display, result))
    { processorRef.setDisplaySettingsPreference (display); refreshWatchSnapshot();
     #if ! KIRIN_HYPHA_PRE_DISPLAY
      if (hypha::display_settings::reselectsPeak (spectrumView.displaySettingsForTest(), result)) spectrumView.restartPeakLine();
      spectrumView.setDisplaySettings (display);
     #endif
      return; }
    if (result == compareQuickGuideAction)
    {
        if (! isPost || ! processorRef.stereoWorkflowsSupported() || informationBlockedByBlind()) return;
        using hypha::i18n::tr;
        const auto text = tr ("1. Put PRE before the processing and POST after it. Choose that PRE in POST.") + "\n\n"
            + tr ("2. Use 2MIX for the full mix or TRACK for a single track. Check the comparison before reading Delta.") + "\n\n"
            + tr ("3. MEASURE: SOUND reads the music. AUTO and SIGNAL use a dedicated empty measurement track.") + "\n\n"
            + tr ("4. LISTEN and MATCH are for auditioning. Before export, use END or RETURN and confirm POST is back at its normal level.");
        const auto options = juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::InfoIcon,
            tr ("Quick guide: compare PRE and POST"), text, tr ("Close"), this);
        juce::NativeMessageBox::showAsync (options, [] (int) {});
        return;
    }
    if (result == 20)
    {
        if (observatoryView.onReset) observatoryView.onReset();
    }
    else if (result == 21)
    {
        if (observatoryView.onCapture) observatoryView.onCapture();
    }
    else if (result == 22)
    {
        if (observatoryView.onNote) observatoryView.onNote();
    }
    else if (result == 23)
    {
        if (observatoryView.onLocalBlind) observatoryView.onLocalBlind();
    }
    else if (result == 24)
        openKeysList();
    else if (result == 11 || result == 12)
        handleInformationMenu (result);
    else
        handleCandidateMenu (result, {});
}
