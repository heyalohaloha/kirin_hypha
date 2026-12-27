#include "PluginEditor.h"
#include "HyphaDialog.h"
#include "signal/ProductBlockMessage.h"
#include "HyphaFeedbackLink.h"
#include "HyphaLanguage.h"
#include "HyphaLiveCompareActionResult.h"
#include "HyphaMeterMaterialPreference.h"
#include "HyphaMeterMaterialMenu.h"
#include "HyphaLevelSplitMenu.h"
#include "measure/AutoComparisonEditor.h"
namespace
{
    constexpr int measureSaveOverflowAction = 25, measureAbPinAAction = 26, measureAbPinBAction = 27, measureAbCompareAction = 28, compareQuickGuideAction = 29;
    constexpr int measureAutoMenuAction = 491, measureAutoQuickAction = 492, measureAutoFullAction = 493, measureAutoResumeAction = 494;
    // One item per listed size, "confirm the last choice", then the sizes made from the arriving blocks.
    constexpr auto confirmedChoices = hypha::signal_product::confirmed_buffer::choices;
    constexpr int deviceBufferMenuFirst = 560, deviceBufferLastChoiceAction = 573, deviceBufferOfferedFirst = 574, deviceBufferOfferedLast = 579;
    static_assert (deviceBufferLastChoiceAction == deviceBufferMenuFirst + static_cast<int> (confirmedChoices.size())
                   && deviceBufferOfferedFirst == deviceBufferLastChoiceAction + 1 && deviceBufferOfferedLast - deviceBufferOfferedFirst == 5); // Offered
#include "PluginEditorDeviceBufferSizes.h"
    enum class MenuRoute { ordinary, save, ab, compareAuto, language, signal, measureAuto, measureAutoChoice, deviceBuffer, qualification };
    struct MenuRange { int first, last; MenuRoute route; };
#include "PluginEditorMenuRangeCheck.h"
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
            || hypha::signal_product::signalMenuSelectionExpired (modeRevision, observatoryView.measureFileModeGeneration())
            || informationBlockedByBlind()))
    {
        if (! informationBlockedByBlind()) showActionRefusal ("SIGNAL plan changed. Reopen the menu for the current plan.");
        return; // do not enqueue any old command
    }
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (action == Action::start)
    {
        if (! observatoryView.requestProductStart (false, generation, modeRevision))
            showActionRefusal (observatoryView.signalStartNotice (false, processorRef.signalProductTransientBlock()));
        return;
    }
   #endif
    // Stop carries the action id of the run it was pressed on, not a take number.
    // It reaches that run whatever take it is in, and never a different one.
    // The other actions stay bound to the offer that was pressed.
    if (action == Action::stop)
    {
        if (generation == 0 || generation != processorRef.signalUserActionId())
        {
            showActionRefusal ("That measurement has already ended.");
            return;
        }
        generation = processorRef.signalUserGeneration();
    }
    const bool accepted = processorRef.handleSignalUserAction (action, generation);
    if (action == Action::releaseQuietTail) // and says so once the output is really back
    {
        const juce::String said (signalMuteNotice.answer (accepted, processorRef.signalProductReleaseHint()));
        said == hypha::SignalMuteNotice::returningText ? showActionNotice (said) : showActionRefusal (said);
    }
    else if (! accepted)
        showActionRefusal ("SIGNAL not accepted. Check SIGNAL and retry");
    else if (action == Action::stop)
        showActionNotice (observatoryView.autoPresented() ? "Stopping AUTO" : "SIGNAL stop requested");
}
// Every enabled MENU leaf must be here (-1: none). A choice without a route does nothing when it is pressed.
int KirinHyphaEditor::operationsMenuRoute (int result)
{
    // Positive leaf IDs only. Disabled descriptions (-1), cancellation
    // (0) and unassigned IDs must never enter an audio command.
    static constexpr MenuRange ranges[] {
        { 2, 2, MenuRoute::ordinary }, { 5, 5, MenuRoute::ordinary },
        { 10, jungleModeMenuAction, MenuRoute::ordinary },
        { 20, 24, MenuRoute::ordinary },               // reset, capture, note, blind, keys
        { measureSaveOverflowAction, measureSaveOverflowAction, MenuRoute::save },
        { measureAbPinAAction, measureAbCompareAction, MenuRoute::ab },
        { compareQuickGuideAction, compareQuickGuideAction, MenuRoute::ordinary },
        { languageEnglishAction, languageJapaneseAction, MenuRoute::language },
        { hypha::meter_material::glassAction, hypha::meter_material::ivoryAction, MenuRoute::ordinary },
        { 40, 48, MenuRoute::ordinary },               // LISTEN
        { signalStartAction, signalReleaseAction, MenuRoute::signal },
        { openSignalSetupAction, openSignalSetupAction, MenuRoute::ordinary },
        { 481, 490, MenuRoute::ordinary },             // rounds
       #if ! defined (KIRIN_HYPHA_U07Q)
        { measureAutoMenuAction, measureAutoMenuAction, MenuRoute::measureAuto },
        { measureAutoQuickAction, measureAutoResumeAction, MenuRoute::measureAutoChoice },
       #endif
        { compareAutoPrevious, compareAutoView, MenuRoute::compareAuto },
        { 498, 499, MenuRoute::ordinary },             // span
        { deviceBufferMenuFirst, deviceBufferLastChoiceAction, MenuRoute::deviceBuffer },
        { deviceBufferOfferedFirst, deviceBufferOfferedLast, MenuRoute::deviceBuffer },
        { 700, 704, MenuRoute::qualification },        // 705 is display only
        { hypha::display_settings::firstAction,
          hypha::display_settings::firstAction + hypha::display_settings::fieldCount * 10 - 1, MenuRoute::ordinary },
        { hypha::level_split::firstAction, hypha::level_split::lastAction, MenuRoute::ordinary },
        { hypha::feedback_link::menuAction, hypha::feedback_link::menuAction, MenuRoute::ordinary },
        { osTrialMenuFirst, osTrialMenuFirst + static_cast<int> (OsTrialMenuPlace::count) - 1, MenuRoute::ordinary }
    };
    static_assert (disjointMenuRanges (ranges), "overlapping operations menu IDs");
    static_assert (languageJapaneseAction == languageEnglishAction + 1);
    static_assert (signalStopAction == signalStartAction + 1 && signalReleaseAction == signalStopAction + 1);
    static_assert (measureAbPinBAction == measureAbPinAAction + 1 && measureAbCompareAction == measureAbPinBAction + 1);
    for (const auto& range : ranges)
        if (result >= range.first && result <= range.last) return static_cast<int> (range.route);
    return -1;
}
void KirinHyphaEditor::showOperationsMenu (juce::Component* bufferAnchor) // non-null: only the buffer sizes, there
{
    processorRef.refreshLicenseForUserAction();
    const auto options = hypha::kirin_popup::options (bufferAnchor != nullptr ? *bufferAnchor
        : observatoryView.operationsMenuAnchor(), *this, getWidth());
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    const auto saveResult = observatoryView.measureFileOverflowToken();
    const auto saveModeGeneration = observatoryView.measureFileModeGeneration();
    const auto abOffer = std::make_tuple (observatoryView.measureAbMenuOffer(), autoComparisonIntent(), previousAutoCopyOffer());
    const auto signalGeneration = processorRef.signalUserGeneration();
    const auto signalAction = processorRef.signalUserActionId();
    const auto listen = processorRef.liveCompareListenSession(), pair = processorRef.restoreOrPairTicket();
    auto bufferOffer = KirinHyphaProcessorBase::DeviceBufferMenu {};
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (isPost && ! informationBlockedByBlind()) bufferOffer = processorRef.deviceBufferMenu();
   #endif
    auto menu = bufferAnchor != nullptr ? deviceBufferSizes (bufferOffer) : operationsMenu (bufferOffer);
    menu.setLookAndFeel (&pairMenuLookAndFeel()); // the sizes alone have no parent to inherit a Japanese face from
    menu.showMenuAsync (options, [safe, saveResult, saveModeGeneration, abOffer, signalGeneration, signalAction, listen, pair, bufferOffer] (int result)
    {
        if (safe == nullptr) return;
        const auto found = operationsMenuRoute (result);
        if (found < 0) return;
        const auto route = static_cast<MenuRoute> (found);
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
            safe->requestSignal (action, action == Action::stop ? signalAction : signalGeneration, saveModeGeneration);
            return;
        }
       #if ! defined (KIRIN_HYPHA_U07Q)
        if (route == MenuRoute::measureAutoChoice)
        {
            if (safe->isPost && safe->isVisible() && (safe->getPeer() == nullptr || safe->isShowing())
                && ! safe->informationBlockedByBlind()
                && safe->observatoryView.measureFileModeGeneration() == saveModeGeneration)
                {
                if (result == measureAutoResumeAction) safe->observatoryView.selectAutoResumeFromMenu();
                else safe->observatoryView.selectAutoPlanFromMenu (result == measureAutoFullAction ? 1 : 0);
            }
            else if (! safe->informationBlockedByBlind()) safe->showActionRefusal ("The choice changed. Press again.");
            return;
        }
        if (route == MenuRoute::measureAuto)
        {
            if (safe->isPost && safe->isVisible()
                && (safe->getPeer() == nullptr || safe->isShowing())
                && ! safe->informationBlockedByBlind() && safe->observatoryView.autoPresented())
            {
                if (! safe->observatoryView.requestProductStart (true, signalGeneration, saveModeGeneration))
                    safe->showActionRefusal (hypha::i18n::tr (hypha::measure_face::MeasureLayout::rejectedRequest (true)));
            }
            else if (safe->isPost)
            {
                safe->observatoryView.observeRejectedLogicAutoPress (signalGeneration);
                if (! safe->informationBlockedByBlind())
                    safe->showActionRefusal (hypha::i18n::tr (hypha::measure_face::MeasureLayout::rejectedRequest (true)));
            }
            return;
        }
       #endif
        if (route == MenuRoute::save)
        {
            // The same result token can reappear after switching away and
            // back. Do not let the old menu authorize a new save chooser.
            if (saveResult != 0 && safe->observatoryView.measureFileModeGeneration() == saveModeGeneration)
                safe->chooseMeasureResultFile (saveResult);
            else if (! safe->informationBlockedByBlind())
                safe->showActionRefusal ("No result saved. Open MEASURE and save the current result.");
            return;
        }
        if (route == MenuRoute::compareAuto)
        {
            if (result == compareAutoPrevious) return safe->showPreviousAutoCopy (std::get<2> (abOffer));
            return safe->showAutoComparison (result == compareAutoPin, std::get<1> (abOffer), saveModeGeneration, pair);
        }
        if (route == MenuRoute::ab)
        {
            if (! safe->informationBlockedByBlind())
            {
                const auto slot = static_cast<std::uint8_t> (result == measureAbPinAAction ? KIRIN_MEASURE_AB_SLOT_A
                    : result == measureAbPinBAction ? KIRIN_MEASURE_AB_SLOT_B : 0);
                safe->observatoryView.selectMeasureAbFromMenu (std::get<0> (abOffer), slot);
            }
            return;
        }
        // Actions shown for a named source/session must not apply to a later one.
        if (result == 41 || result == 42 || result == 43 || result == 46 || result == 47 || result == 48)
        {
            if (safe->informationBlockedByBlind()) return;
            if (! hypha::live_compare_ui::sameListenMenu (listen, safe->processorRef.liveCompareListenSession(),
                                                         pair, safe->processorRef.restoreOrPairTicket()))
            {
                safe->showRefusal ("The choice changed. Press again.");
                return;
            }
        }
        if (route == MenuRoute::deviceBuffer)
        {
           #if ! defined (KIRIN_HYPHA_U07Q)
            if (! safe->isPost || ! safe->isVisible() || safe->informationBlockedByBlind()) return;
            const auto frames = hypha::signal_product::confirmed_buffer::menuChoice ( // as shown, not as arriving now
                static_cast<size_t> (result - deviceBufferMenuFirst), bufferOffer.offered, bufferOffer.remembered);
            if (pair != safe->processorRef.restoreOrPairTicket()
                || ! safe->processorRef.confirmDeviceBuffer (frames, bufferOffer))
            {
                const auto doubt = safe->processorRef.deviceBufferDoubt();
                safe->showActionRefusal (doubt.delivered == 0
                    ? hypha::i18n::tr ("Could not confirm the device buffer. Keep the DAW stopped and active, then choose again.")
                    : hypha::i18n::tr ("Arriving {delivered}. DAW says {chosen}? Choose {chosen} again")
                          .replace ("{chosen}", juce::String (doubt.frames))
                          .replace ("{delivered}", juce::String (doubt.delivered)));
            }
            else if (bufferOffer.delivered > frames) // taken; say why the arriving size differs
                safe->showActionNotice (hypha::i18n::tr ("Audio arrives in {delivered} now.")
                                            .replace ("{delivered}", juce::String (bufferOffer.delivered)));
           #endif
            return;
        }
        if (route == MenuRoute::ordinary) safe->handleOperationsMenu (result);
    });
}
// MENU as it stands now, every level (built apart from showing it, so a test reads what is offered).
juce::PopupMenu KirinHyphaEditor::operationsMenu (const KirinHyphaProcessorBase::DeviceBufferMenu& device)
{
   #if defined (KIRIN_HYPHA_U07Q)
    juce::ignoreUnused (device);
   #endif
    const bool recording = processorRef.isRecording();
    const bool stereoWorkflows = processorRef.stereoWorkflowsSupported();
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
    if (isPost && stereoWorkflows && recording)
    {
        menu.addSectionHeader ("Record");
        menu.addItem (5, "Stop selected pair");
        menu.addItem (2, "All Stop: active POSTs");
        menu.addSeparator();
    }
    menu.addSectionHeader ("Measurement");
    if (processorRef.projectStateCouldNotBeRead() && ! informationBlockedByBlind())
        menu.addSectionHeader (hypha::i18n::tr ("Could not read the saved Hypha settings. Reopen a copy saved with a compatible version."));
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (! informationBlockedByBlind() && hypha::output_owner::signalExportHoldNotice (isPost, processorRef.outputStates()))
        menu.addSectionHeader (hypha::i18n::tr ("Wait for SIGNAL output to return before rendering."));
   #endif
    if (isPost && observatoryView.measurePanelVisible() && processorRef.restoredMeasureModeDefaulted()
        && ! informationBlockedByBlind())
        menu.addSectionHeader (hypha::i18n::tr ("Saved MEASURE view is missing or invalid. Showing the default."));
    if (isPost && observatoryView.measurePanelVisible() && ! informationBlockedByBlind())
        menu.addSectionHeader (hypha::i18n::tr ("The project remembers the MEASURE view, not live results. Save results separately."));
    menu.addItem (20, "Reset Meter Session");
   #if ! defined (KIRIN_HYPHA_U07Q)
    // The general menu can restore the visible setup, never a sealed or armed result.
    if (isPost && stereoWorkflows && ! recording && ! informationBlockedByBlind()
        && ! observatoryView.measureResponsePresented())
        menu.addItem (openSignalSetupAction, hypha::i18n::tr ("Open SIGNAL setup"));
   #endif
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
       #if defined (KIRIN_HYPHA_U07Q)
        menu.addItem (signalStartAction, hypha::i18n::tr (ready ? "Start SIGNAL measurement"
                                                              : "SIGNAL measurement is not ready"), ready);
       #else
        menu.addItem (signalStartAction, ready ? observatoryView.signalMenuStartLabel()
                                              : observatoryView.signalStartNotice (true, processorRef.signalProductTransientBlock()), ready);
       #endif
    }
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (isPost && observatoryView.autoPresented() && ! informationBlockedByBlind())
    {
        const bool ready = observatoryView.canRequestProductStart (
            true, processorRef.signalUserGeneration(), observatoryView.measureFileModeGeneration());
        const auto observed = processorRef.signalProductTransientBlock();
        const auto reason = observed ? juce::String (observed) : processorRef.stoppedMeasurePreparationFeedback();
        const auto why = hypha::i18n::tr (hypha::measure_face::MeasureLayout::blockText (reason));
        menu.addItem (measureAutoMenuAction, ready ? hypha::i18n::tr ("Start AUTO measurement")
                                                 : why.upToFirstOccurrenceOf ("\n", false, false), ready);
    }
    if (isPost && ! informationBlockedByBlind())
        if (const auto choice = observatoryView.autoPlanMenuChoice(); choice >= 0)
        {
            juce::PopupMenu duration;
            const auto label = [] (const char* name, std::uint8_t plan) {
                return juce::String (name) + " (" + hypha::i18n::tr ("about {minutes} min")
                    .replace ("{minutes}", juce::String (static_cast<int> (kirin_hypha_auto_plan_minutes (plan)))) + ")";
            };
            const bool resumes = observatoryView.autoResumeChosen();
            if (observatoryView.autoResumeInMenu())
                duration.addItem (measureAutoResumeAction, hypha::i18n::tr ("Resume"), true, resumes);
            duration.addItem (measureAutoQuickAction, label ("QUICK", 0), true, ! resumes && choice == 0);
            duration.addItem (measureAutoFullAction, label ("FULL", 1), true, ! resumes && choice == 1);
            menu.addSubMenu (hypha::i18n::tr ("AUTO duration"), duration);
        }
    // A host whose plug-in API cannot report its device buffer: the user
    // confirms the DAW setting once per preparation (never a callback size).
    if (isPost && ! informationBlockedByBlind())
        if (device.eligible)
        {
            menu.addSubMenu (hypha::i18n::tr ("Device buffer for AUTO and SIGNAL"), deviceBufferSizes (device));
        }
   #endif
    if (isPost && (processorRef.signalUserGeneration() != 0 || processorRef.signalMuteWaiting()))
    {
        // Stop does not depend on the editor still displaying the measurement.
        if (processorRef.signalUserGeneration() != 0)
            menu.addItem (signalStopAction, hypha::i18n::tr ("Stop SIGNAL measurement"));
        menu.addItem (signalReleaseAction, hypha::i18n::tr ("Release SIGNAL output now"));
    }
    if (isPost)
    {
        if (! informationBlockedByBlind())
        {
            if (observatoryView.measureFileOverflowToken() != 0)
                menu.addItem (measureSaveOverflowAction, "Save result");
            appendAutoComparisonMenu (menu, compareAutoPin, compareAutoView);
            if (previousAutoCopyOffer()) menu.addItem (compareAutoPrevious, hypha::i18n::tr ("Show previous AUTO copy"));
            const auto abOffer = observatoryView.measureAbMenuOffer();
            if (abOffer.pin)
            {
                menu.addItem (measureAbPinAAction, hypha::i18n::tr ("Pin the measured curve as A"));
                menu.addItem (measureAbPinBAction, hypha::i18n::tr ("Pin the measured curve as B"));
            }
            if (abOffer.compare)
                menu.addItem (measureAbCompareAction, hypha::i18n::tr ("Compare measured curves, not audio"), true, abOffer.selected);
        }
        if (observatoryDomain != hypha::observatory::Domain::reference)
            menu.addItem (21, hypha::i18n::tr ("Save measurement image (PNG only)"));
        else
            menu.addItem (21, "Save measurement image: not on REFERENCE", false);
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        addLiveCompareMenu (menu, recording);
       #endif
    }
    menu.addSeparator();
    menu.addSectionHeader ("Display");
    hypha::meter_material::addMenu (menu, hypha::MeterMaterialPreference::shared().material());
    if (observatoryDomain == hypha::observatory::Domain::level)
        hypha::level_split::addMenu (menu, observatoryView.levelSplit.position());
    hypha::display_settings::addMenu (menu, processorRef.displaySettings.get(), isPost);
    if (stereoWorkflows)
    {
        menu.addItem (11, "Hybrid VU during DAW recording", true,
                      processorRef.hybridVuOnRecordPreference());
        if (observatoryView.hybridVuShownByRecording())
            menu.addItem (12, "Show selected view for this take");
    }
    menu.addItem (10, "Show hover help", true,
                  hypha::HoverHelpPreference::shared().isEnabled());
    if (isPost && stereoWorkflows && ! informationBlockedByBlind())
        menu.addItem (compareQuickGuideAction, hypha::i18n::tr ("Quick guide: compare PRE and POST"));
    menu.addItem (24, hypha::i18n::tr ("Keyboard shortcuts"));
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
        if (persisted) return feedbackStrip.faults.resolved ({ hypha::fault::Id::settings, hypha::fault::Operation::material });
        return showToast ("Meter finish changed for this session only");
    }
    if (const auto split = hypha::level_split::menuChoice (result))
    { observatoryView.levelSplit.choose (*split); return; }
    auto display = processorRef.displaySettings.get();
    if (hypha::display_settings::choose (display, result))
    { processorRef.setDisplaySettingsPreference (display); refreshWatchSnapshot();
     #if ! KIRIN_HYPHA_PRE_DISPLAY
      if (hypha::display_settings::reselectsPeak (spectrumView.displaySettingsForTest(), result)) spectrumView.restartPeakLine();
      spectrumView.setDisplaySettings (display);
     #endif
      return; }
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (result == openSignalSetupAction)
    {
        if (! isPost || ! processorRef.stereoWorkflowsSupported()
            || informationBlockedByBlind() || ! isVisible() || (getPeer() != nullptr && ! isShowing())) return;
        if (processorRef.isRecording())
        {
            showActionRefusal ("Stop recording to set up SIGNAL");
            return;
        }
        requestObservatoryDomain (hypha::observatory::Domain::measure);
        if (! observatoryView.measurePanelVisible() || observatoryView.refuseBusyMeasureSwitch()) return;
        cancelMeasureResultFile();
        observatoryView.restoreMeasureMode (2u);
        processorRef.setMeasureModePreference (2u);
        showActionNotice (hypha::i18n::tr ("Keep the DAW stopped and active. When SIGNAL is ready, start a new measurement."));
        return;
    }
   #endif
    if (result == compareQuickGuideAction)
    {
        if (! isPost || ! processorRef.stereoWorkflowsSupported() || informationBlockedByBlind()) return;
        using hypha::i18n::tr;
        const auto text = tr ("1. Put PRE before the processing and POST after it. Choose that PRE in POST.") + "\n\n"
            + tr ("2. Use 2MIX for the full mix or TRACK for a single track. Check the comparison before reading Delta.") + "\n\n"
            + tr ("3. MEASURE: SOUND reads the music. AUTO and SIGNAL use a dedicated empty measurement track.") + "\n\n"
            + tr ("4. LISTEN and MATCH are for auditioning. Before export, use END or RETURN and confirm POST is back at its normal level.");
        infoDialog = hypha::dialog::info (*this, tr ("Quick guide: compare PRE and POST"), text);
        hypha::dialog::ask (*infoDialog, *this);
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
    else if (result == 22) return; // retired NOTE action; ignore stale menu callback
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
