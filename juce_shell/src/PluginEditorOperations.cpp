#include "PluginEditor.h"
#include "HyphaFeedbackLink.h"
#include "HyphaKeepAvailability.h"
#include "HyphaLanguage.h"
#include "HyphaMeterMaterialPreference.h"
#include "HyphaMeterMaterialMenu.h"

namespace
{
    constexpr int measureSaveOverflowAction = 25, measureAbPinAAction = 26,
                  measureAbPinBAction = 27, measureAbCompareAction = 28;
    constexpr int signalStartAction = 29, signalStopAction = 30, signalReleaseAction = 31;
    juce::String allKeepMenuLabel (int nReady)
    {
        return juce::String ("All Keep: ") + juce::String (nReady) + " ready POST"
             + (nReady == 1 ? "" : "s");
    }

}

#if defined (KIRIN_HYPHA_U07Q)
namespace
{
    constexpr const char* qualificationNames[] {
        "Use as source PRE", "Passive A after PRE", "Passive B after POST",
        "Save passive settings / reset series", "Prepare next SIGNAL take",
        "Release SIGNAL output after quiet" };
    constexpr const char* pressNames[] { "PRE", "A", "B", "703 Save", "704 Prepare", "Release" };

    // Display only. Never feed the trace into role selection, service or release.
    // A later controller transition supersedes it; a timer repaint does not.
    void tracePress (juce::Label& label, const juce::String& status, const juce::String& event)
    {
        auto& props = label.getProperties();
        const int n = int (props.getWithDefault ("u07qSerial", 0)) % 999 + 1;
        props.set ("u07qSerial", n);
        props.set ("u07qStatus", status);
        // Keep an active warning first even when the host presents a narrow editor.
        juce::String text = "U07Q | ";
        const bool role = status == "U07Q | PRE" || status == "U07Q | Passive A" || status == "U07Q | Passive B";
        const auto current = status.fromFirstOccurrenceOf ("U07Q | ", false, false);
        if (! role && status != "U07Q | NOT FOR DISTRIBUTION") text << current << " | ";
        text << n << " " << event;
        if (role) text << " | " << current;
        props.set ("u07qTrace", text);
        label.setText (text, juce::dontSendNotification);
        label.setTitle (text);
    }

    // The onClick closure owns this listener. Observe a real down even if the
    // host cancels the click. Do not dispatch commands from a mouse event.
    struct QualificationPress final : juce::MouseListener
    {
        QualificationPress (juce::TextButton& b, juce::Label& l, KirinHyphaProcessorBase& p, int i)
            : button (b), label (l), processor (p), index (i) { button.addMouseListener (this, false); }
        ~QualificationPress() override { button.removeMouseListener (this); }
        void mouseDown (const juce::MouseEvent&) override
        {
            down = true;
            tracePress (label, processor.qualification.status(), juce::String ("DOWN ") + pressNames[index]);
        }
        void mouseUp (const juce::MouseEvent&) override { down = false; }
        const char* click() const { return down ? "DOWN+CLICK " : "CLICK "; }
        juce::Component& button;
        juce::Label& label;
        KirinHyphaProcessorBase& processor;
        int index;
        bool down = false;
    };

    bool qualificationActionAllowed (bool post, int id)
    {
        return post ? (id >= 703 && id <= 704) : (id >= 700 && id <= 702);
    }

    juce::String qualificationResult (KirinHyphaProcessorBase& processor, juce::Label& label,
                                      int id, const char* source)
    {
        const auto notice = processor.qualification.action (processor, id);
        const auto status = processor.qualification.status();
        juce::String event (source);
        if (id != 703) event << pressNames[id - 700];
        if (notice != status)
        {
            if (id != 703) event << ": ";
            event << notice.fromFirstOccurrenceOf ("U07Q | ", false, false);
        }
        tracePress (label, status, event);
        return notice;
    }
}

void KirinHyphaEditor::setupQualification()
{
    qualificationText.setColour (juce::Label::backgroundColourId, juce::Colour (0xff15202d));
    qualificationText.setColour (juce::Label::textColourId, juce::Colour (0xffebf3ff));
    addAndMakeVisible (qualificationText);
    // Identify the qualification build without fabricating a press or hiding warnings.
    const auto initialStatus = processorRef.qualification.status();
    auto& props = qualificationText.getProperties();
    props.set ("u07qStatus", initialStatus);
    props.set ("u07qTrace", initialStatus + " | CLICK-ON-DOWN");
    constexpr int count = 3;
    for (int i = 0; i < count; ++i)
    {
        const int index = (isPost ? 3 : 0) + i;
        auto& button = qualificationButtons[static_cast<size_t> (i)];
        button.setButtonText (qualificationNames[index]);
        button.setTitle (button.getButtonText());
        button.setToggleable (! isPost);
        button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff1a7463));
        button.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        button.setTooltip (button.getButtonText());
        // JUCE calls Button::mouseDown before mouse listeners. A later DOWN
        // trace would overwrite the onClick verdict. Keep Prepare and Release on UP.
        std::shared_ptr<QualificationPress> press;
        if (index <= 3)
            button.setTriggeredOnMouseDown (true);
        else
            press = std::make_shared<QualificationPress> (button, qualificationText, processorRef, index);
        if (index == 5)
        {
            button.onClick = [this, press] {
                tracePress (qualificationText, processorRef.qualification.status(),
                            juce::String (press->click()) + "Release");
                using Action = hypha::signal_measure::NativeCallback::UserAction;
                if (isPost && qualificationReleaseGeneration != 0
                    && qualificationReleaseGeneration == processorRef.signalUserGeneration())
                    requestSignal (Action::releaseQuietTail, qualificationReleaseGeneration,
                                   observatoryView.measureFileModeGeneration());
            };
        }
        else button.onClick = [this, index, press] {
            const int id = 700 + index;
            if (! qualificationActionAllowed (isPost, id)) return;
            const auto notice = qualificationResult (processorRef, qualificationText, id,
                                                     press ? press->click() : "CLICK-ON-DOWN ");
            updateQualification();
            showActionNotice (notice);
        };
        addAndMakeVisible (button);
    }
    updateQualification();
}

void KirinHyphaEditor::qualificationAction (int id)
{
    if (! qualificationActionAllowed (isPost, id)) return;
    const auto notice = qualificationResult (processorRef, qualificationText, id, "MENU ");
    updateQualification(); // Busy or rejected requests must not latch the new role.
    showActionNotice (notice);
}

void KirinHyphaEditor::updateQualification()
{
    const auto status = processorRef.qualification.status();
    auto& props = qualificationText.getProperties();
    if (props.getWithDefault ("u07qStatus", {}).toString() != status)
        props.remove ("u07qTrace");
    const auto heading = props.getWithDefault ("u07qTrace", status).toString();
    if (qualificationText.getText() != heading)
    {
        qualificationText.setText (heading, juce::dontSendNotification);
        qualificationText.setTitle (heading);
    }
    if (isPost)
    {
        auto& release = qualificationButtons[2];
        // A held button must not authorize a later trial.
        if (! release.isDown()) qualificationReleaseGeneration = processorRef.signalUserGeneration();
        release.setEnabled (qualificationReleaseGeneration != 0);
        return;
    }
    // Controller starts as PRE. Only a successful 700/701/702 changes
    // this participant's role; POST-only messages are not selections.
    const int role = status == "U07Q | Passive A" ? 1 : status == "U07Q | Passive B" ? 2
                   : status == "U07Q | PRE" || status == "U07Q | NOT FOR DISTRIBUTION" ? 0 : -1;
    for (int i = 0; i < 3; ++i)
        qualificationButtons[static_cast<size_t> (i)].setToggleState (i == role, juce::dontSendNotification);
}

void KirinHyphaEditor::layoutQualification()
{
    if (getWidth() <= 0 || getHeight() <= 0 || scaleRoot.getWidth() <= 0 || scaleRoot.getHeight() <= 0) return;
    // Keep MENU and all existing controls usable, including at the
    // smallest PRE size: reserve space instead of covering the header.
    const int buttonsWidth = isPost ? 705 : 500;
    const bool narrow = getWidth() < buttonsWidth + 325;
    const bool stack = isPost && getWidth() < 525;
    const int height = stack ? 85 : narrow ? 44 : 28;
    auto row = getLocalBounds().removeFromTop (height);
    qualificationText.setBounds (narrow ? row.removeFromTop (19) : row.removeFromLeft (row.getWidth() - buttonsWidth));
    constexpr int count = 3;
    for (int i = 0; i < count; ++i)
    {
        const int width = isPost && i == 0 ? row.getWidth() * 36 / 100 : row.getWidth() / (count - i);
        auto cell = stack ? row.removeFromTop (22) : row.removeFromLeft (width);
        qualificationButtons[static_cast<size_t> (i)].setBounds (cell.reduced (1));
    }
    const float scale = juce::jmin (float (getWidth()) / float (scaleRoot.getWidth()),
                                    float (juce::jmax (1, getHeight() - height)) / float (scaleRoot.getHeight()));
    const float inset = (float (getWidth()) - scale * float (scaleRoot.getWidth())) * 0.5f;
    scaleRoot.setTransform (juce::AffineTransform::scale (scale).translated (inset, float (height)));
}
#endif

void KirinHyphaEditor::requestSignal (hypha::signal_measure::NativeCallback::UserAction action,
                                      std::uint64_t generation, std::uint64_t modeRevision)
{
    using Action = hypha::signal_measure::NativeCallback::UserAction;
    if (action == Action::start
        && (! isVisible() || (getPeer() != nullptr && ! isShowing())
            || ! observatoryView.measureResponsePresented()
            || observatoryView.measureFileModeGeneration() != modeRevision || informationBlockedByBlind()))
        return;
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
   #if defined (KIRIN_HYPHA_U07Q)
        if (result >= 700 && result <= 704)
        {
            safe->qualificationAction (result);
            return;
        }
   #endif
        if (result == signalStartAction || result == signalStopAction || result == signalReleaseAction)
        {
            using Action = hypha::signal_measure::NativeCallback::UserAction;
            const auto action = result == signalStartAction ? Action::start
                              : result == signalStopAction ? Action::stop : Action::releaseQuietTail;
            safe->requestSignal (action, signalGeneration, saveModeGeneration);
            return;
        }
        if (result == measureSaveOverflowAction)
        {
            // The same result token can reappear after switching away and
            // back. Do not let the old menu authorize a new save chooser.
            if (saveResult != 0 && safe->observatoryView.measureFileModeGeneration() == saveModeGeneration)
                safe->chooseMeasureResultFile (saveResult);
            return;
        }
        if (result == measureAbPinAAction || result == measureAbPinBAction || result == measureAbCompareAction)
        {
            if (! safe->informationBlockedByBlind())
            {
                const auto slot = static_cast<std::uint8_t> (result == measureAbPinAAction ? KIRIN_MEASURE_AB_SLOT_A
                    : result == measureAbPinBAction ? KIRIN_MEASURE_AB_SLOT_B : 0);
                safe->observatoryView.selectMeasureAbFromMenu (abOffer, slot);
            }
            return;
        }
        safe->handleOperationsMenu (result);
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
        menu.addItem (703, qualificationNames[3]);
        menu.addItem (704, qualificationNames[4]);
    }
    else
    {
        menu.addItem (700, qualificationNames[0]);
        menu.addItem (701, qualificationNames[1]);
        menu.addItem (702, qualificationNames[2]);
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
    if (isPost && observatoryView.measureResponsePresented() && ! informationBlockedByBlind())
    {
        const bool ready = processorRef.signalUserCanStart();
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
    if (handleLiveCompareMenu (result)) return;
   #endif
    if (result == hypha::feedback_link::menuAction)
    {
        openProductFeedback();
        return;
    }
    if (handleOsTrialMenu (result)) return;
    if (handleLanguageMenu (result)) return;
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
