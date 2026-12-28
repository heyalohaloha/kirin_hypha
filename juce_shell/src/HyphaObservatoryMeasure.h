#include "measure/MeasureActions.h"
#include "measure/PreparationNoticeView.h"
// Included inside HyphaObservatoryView; used by the editor's message thread.
public:
    bool refuseBusyMeasureSwitch()
    {
        if (! measureBusy()) return false;
        refuseAction (i18n::tr ("Measuring. Press Stop first to switch."));
        return true;
    }
    void restoreMeasureMode (std::uint8_t mode)
    {
        if (role != Role::post || mode > 2u || displayedMeasureMode == mode) return;
        if (mode != 2u)
        {
            preferredAutoResult = {};
            measureAuto.setDescription ({});
            measureAuto.setTooltip ({});
        }
        auto& button = mode == 1u ? measureSound : mode == 2u ? measureSignal : measureAuto;
        button.setToggleState (true, juce::dontSendNotification);
        adoptMeasureMode (mode);
    }
#include "measure/MeasureHeadingKey.h"
    // The mute notice is up or gone. Returns the place of the AUTO heading it stands for
    // (it says the same thing), empty while this screen draws no such heading.
    juce::Rectangle<int> setMuteNoticeShown (bool shown)
    {
        if (measurement.muteNotice != shown)
        {
            measurement.muteNotice = shown;
            if (autoPresented()) layoutPlanControls (bodyArea, true);
            repaint (bodyArea);
        }
        if (! autoPresented() || measureDisclosureBlocked || ! measurement.noticeSaysHeading()) return {};
        auto panel = measure_face::MeasureLayout::content (bodyArea);
        return panel.removeFromTop (measure_face::autoReasonBand (presentationContext(), measurement, bodyArea, measureFileToken != 0));
    }
    std::function<void (std::uint8_t)> onMeasureModeChanged;
    std::function<bool (std::uint64_t)> onStopPreTestSignal;
    void setPreTestSignal (std::uint64_t generation, const juce::String& title, const juce::String& stop)
    {
        if (role != Role::pre || (generation == preTestSignalGeneration
            && (generation == 0 || title == preTestSignal.getButtonText()))) return;
        const auto wasActive = preTestSignalGeneration != 0;
        preTestSignalGeneration = generation;
        if (generation != 0)
        {
            if (preTestSignal.getParentComponent() == nullptr)
            {
                addChildComponent (preTestSignal);
                preTestSignal.setComponentID ("measure-pre-test-signal-stop");
                preTestSignal.onStateChange = [this] { if (preTestSignal.isDown()) preStopPressed = preTestSignalGeneration; };
                preTestSignal.onClick = [this] { sendPreStop(); };
            }
            preTestSignal.setButtonText (title);
            preTestSignal.setTitle (stop);
            preTestSignal.setTooltip (stop);
        }
        if (wasActive != (generation != 0)) resized();
    }

    std::function<void (bool, std::uint64_t, std::uint64_t)> onSignalRequest;
    // action: the series of takes on screen (0: the generation names it). Stop sends it.
    void setSignalControls (std::uint64_t generation, bool ready, juce::String blocker = {}, bool familyMissing = false,
                            std::uint64_t action = 0)
    {
        signalAction = generation == 0 ? 0 : action != 0 ? action : generation;
        noticeLongPreparation (ready, blocker); controlBlock = std::move (blocker);
        signalGeneration = generation;
        signalReady = ready;
        stoppedFamilyMissing = familyMissing;
        pollDeviceBuffer();
        refreshPlanControls();
        const auto why = i18n::tr (measure_face::MeasureLayout::blockText (measureCopyCode (measureBlockCode())));
        const bool askBuffer = deviceBufferAsked();
        const bool startAvailable = askBuffer || (ready && generation != 0 && ! hasSelectedPlan());
        const auto blockedStart = i18n::tr (ready && hasSelectedPlan()
            ? juce::String ("A SIGNAL plan is selected.\nUse its measurement control.")
            : measure_face::MeasureLayout::startBlockText (measureCopyCode (measureBlockCode())));
        const auto startHelp = askBuffer ? measure_face::chooseDeviceBufferHelp (measureCopyCode (measureBlockCode()),
            [] (const char* text) { return i18n::tr (text); }) : startAvailable ? i18n::tr ("Start SIGNAL measurement") : blockedStart;
        signalStart.setDescription (startHelp);
        signalStart.setTooltip (startHelp);
        signalStart.setPrimary (true), signalStart.setButtonText (askBuffer ? i18n::tr (measure_face::chooseDeviceBufferLabel) : juce::String ("Start"));
        signalStart.setTitle (startAvailable ? signalStart.getButtonText() : blockedStart);
        ::hypha::unavailable::set (signalStart, startAvailable, blockedStart);
        ::hypha::unavailable::set (signalStop, generation != 0, why);
        settleStopPresses();
    }

    void setMeasureStatusCaption (juce::String caption)
    {
        if (deviceBufferAsked()) caption = i18n::tr (measure_face::chooseDeviceBufferReason (measureCopyCode (measureBlockCode())));
        if (caption == measureStatusCaption) return;
        measureStatusCaption = std::move (caption);
        repaint();
    }
    void setMeasureDisclosureBlocked (bool blocked)
    {
        if (measureDisclosureBlocked == blocked) return;
        measureDisclosureBlocked = blocked;
        if (blocked)
        {
            clearMeasureTransientPresentation(), (*results)[1] = {}; // the SOUND copy goes with it
            setMeasureFilePresentation (0);
        }
        layoutSignalActions (bodyArea, ! blocked), layoutMeasureFile (bodyArea, ! blocked);
        repaint();
    }
    bool measurePanelVisible() const noexcept
    {
        return selectedDomain == Domain::measure && role == Role::post && ! measurementOnlySurround
            && ! recordDisplayShowing() && ! hybridVuVisible();
    }
    bool measureLiveSelected() const noexcept
    {
        return measurePanelVisible() && measureSound.getToggleState() && ! measureDisclosureBlocked;
    }
    juce::String signalStartNotice (bool menu, const char* current = nullptr) const
    {
        if (! hasSelectedPlan()) return i18n::tr ("Select the measurement plan again");
        if (selectedSignal().passive())
        {
            const auto text = i18n::tr (menu
                ? measure_face::MeasureLayout::compactBlockText ("BLOCKED PLAN LISTEN ONLY")
                : measure_face::MeasureLayout::blockText ("BLOCKED PLAN LISTEN ONLY"));
            return menu ? text.replace ("\n", " / ") : text;
        }
        const juce::String currentReason (current == nullptr ? "" : current);
        const auto code = (measure_face::MeasureLayout::preferObservedAaxBlock (currentReason) || measure_face::preferObservedPlaybackNotice (currentReason.toRawUTF8())) ? currentReason : measureCopyCode (measureBlockCode());
        if (! code.startsWith ("BLOCKED ") || code == "BLOCKED ADMISSION") return refusalText (false);
        if (! menu)
            return i18n::tr (measure_face::MeasureLayout::blockText (code));
        const auto text = i18n::tr (measure_face::MeasureLayout::compactBlockText (code));
        // On these rows the second line alone loses what is being checked.
        // Keep the existing single-line action for other reasons.
        if (code == measure_face::unverifiedStoppedCopy
            || measure_face::showUnverifiedStoppedCopy (stoppedFamilyMissing, true,
                { code.toRawUTF8(), code.getNumBytesAsUTF8() })
            || code == "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY"
            || code == "BLOCKED CUBASE READING PAIR"
            || code == "BLOCKED VST CALLBACK SIZE CHANGING"
            || code == "BLOCKED WIN SIGNAL FAMILY" || code == "BLOCKED WIN SIGNAL CLOCK"
            || code == "BLOCKED WIN SIGNAL BUFFER")
            return text.replace ("\n", " / ");
        return text.containsChar ('\n') ? text.fromLastOccurrenceOf ("\n", false, false) : text;
    }
    juce::String signalMenuStartLabel() const
    {
        const auto label = repeatPlan.getButtonText();
        return repeatPlan.isVisible() && label.isNotEmpty() && label != i18n::tr ("REMEASURE") ? label : i18n::tr ("Start SIGNAL measurement");
    }
    bool measureResponsePresented() const noexcept
    {
        return measurePanelVisible() && measureSignal.getToggleState();
    }
    #include "measure/MeasureAbActions.h"

    bool measureFilePresented() const noexcept
    {
        const auto& a = measurement.automatic;
        return measurePanelVisible() && (displayedMeasureMode != 0 || (a.run && a.measured > 0 && a.fileToken))
            && ! measureDisclosureBlocked && ! measureAbSelected()
            && (displayedMeasureMode != 2 || measurement.signal.fileResultVisible());
    }
    std::uint64_t measureFileOverflowToken() const noexcept
    {
        return acceptsMeasureFilePresentation (measureFileToken) && ! measureFileButton.isVisible() ? measureFileToken : 0;
    }
    std::uint64_t measureFileModeGeneration() const noexcept { return measureFileModeRevision; }
    std::uint8_t measureFileModeForPresentation (std::uint64_t token) const noexcept
    {
        return acceptsMeasureFilePresentation (token) ? measureFileBoundMode : 255u;
    }
    bool acceptsMeasureFilePresentation (std::uint64_t presented) const noexcept
    {
        return presented != 0 && measureFilePresented() && measureFileToken == presented
            && (displayedMeasureMode != 0 || presented == measurement.automatic.fileToken)
            && measureFileBoundMode == displayedMeasureMode;
    }
    void setMeasureFilePresentation (std::uint64_t presented)
    {
        if (displayedMeasureMode == 0 && presented != measurement.automatic.fileToken) presented = 0;
        // A still-current result is not a result of the newly displayed mode.
        // Remember the mode of its original presentation even when hidden.
        if (presented != 0 && presented != measureFileModeBoundToken)
        {
            measureFileModeBoundToken = presented;
            measureFileBoundMode = displayedMeasureMode;
        }
        if (measureFileBoundMode != displayedMeasureMode) presented = 0;
        if (measureFileToken == presented) return;
        // Closing/blocking the panel revokes the offered action even when
        // the same accepted result is visible again later.
        if (measureFileToken != 0 && ! (presented != 0 && displayedMeasureMode == 1)) ++measureFileModeRevision; // a rolling SOUND value keeps the saved notice
        const bool replacing = presented != 0 && measureFileToken != 0;
        measureFileToken = presented;
        refreshResultRecord();
        if (replacing && displayedMeasureMode != 0) return; // A rolling SOUND value does not change the layout.
        if (! measureFileControlReady)
        {
            measureFileControlReady = true;
            measureFileButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
            addChildComponent (measureFileButton);
            measureFileButton.setComponentID ("measure-save-result");
            measureFileButton.onClick = [this] {
                if (acceptsMeasureFilePresentation (measureFileToken) && onMeasureSaveFile)
                    onMeasureSaveFile (measureFileToken);
                else changedMeasureChoice();
            };
        }
        resized();
    }
    void setSavedAutoFilePresentation (std::uint64_t saved)
    {
        if (savedAutoFilePresentation == saved) return;
        savedAutoFilePresentation = saved;
        layoutMeasureFile (bodyArea, measurePanelVisible());
    }
    std::function<void (std::uint64_t)> onMeasureSaveFile;
    std::function<void()> onMeasureAbViewChanged;

    #include "measure/FinishedSoundPresentation.h"
    #include "measure/ResultRecordView.h"

    void setMeasureSound (const KirinMeasureSoundView& sound, juce::String missing, juce::String summary)
    {
        bool same = sound.count == measureSoundSnapshot.count && sound.count <= KIRIN_MEASURE_SOUND_POINTS
            && missing == measureSoundMissing && summary == measureLiveSummary;
        for (std::uint32_t index = 0; same && index < sound.count; ++index)
        {
            const auto& next = sound.points[index];
            const auto& shown = measureSoundSnapshot.points[index];
            same = observation_equality::fields (
                std::tie (next.seconds_before_cutoff, next.pre_lufs_m, next.post_lufs_m, next.delta_lu),
                std::tie (shown.seconds_before_cutoff, shown.pre_lufs_m, shown.post_lufs_m, shown.delta_lu));
        }
        if (same) return;
        const auto previousState = footerStatusText();
        measureSoundSnapshot = sound;
        measureSoundMissing = std::move (missing);
        measureLiveSummary = std::move (summary);
        if (measureLiveSelected()) repaint();
        repaintFooterIfChanged (previousState);
    }
private:
    void leaveMeasurePresentation()
    {
        measurement.currentAutoItem.clear();
        clearMeasureTransientPresentation (true);
        setMeasureFilePresentation (0);
    }

    void measureAbSelectionChanged()
    {
        ++measureAbMenuRevision, ++measureFileModeRevision;
        setMeasureFilePresentation (0);
        if (onMeasureAbViewChanged) onMeasureAbViewChanged();
        resized();
        repaint();
    }

    void clearMeasureTransientPresentation (bool keepUnsavedSound = false)
    {
        measureSoundSnapshot = {}, measureSoundMissing.clear(), measureLiveSummary.clear();
        // Ordinary navigation retires visible offers, not the unsaved same-trial SOUND result.
        // A disclosure block still discards it.
        if (! keepUnsavedSound || lastSoundSaved) invalidateFinishedSound();
        measureStatusCaption.clear();
        setSignalControls (0, false);
        clearMeasureAbPresentation();
    }
    void attachMeasureControls()
    {
        if (role == Role::post)
        {
            attachPlanControls();
            attachSignalAction (signalStart, true);
            attachSignalAction (signalStop, false);
        }
        measure_face::attachControls (*this, measureAuto, measureSound, measureSignal);
        for (auto* button : { &measureAuto, &measureSound, &measureSignal })
            button->onClick = [this]
            {
                const auto mode = std::uint8_t (measureSound.getToggleState() ? 1u
                                            : measureSignal.getToggleState() ? 2u : 0u);
                if (displayedMeasureMode == mode) return;
                if (refuseBusyMeasureSwitch())
                {
                    auto& selected = displayedMeasureMode == 1u ? measureSound : displayedMeasureMode == 2u ? measureSignal : measureAuto;
                    selected.setToggleState (true, juce::dontSendNotification);
                    return;
                }
                adoptMeasureMode (mode);
                if (onMeasureModeChanged) onMeasureModeChanged (mode);
            };
    }

    void adoptMeasureMode (std::uint8_t mode)
    {
        changingMeasureMode(); measurement.currentAutoItem.clear();
        measurement.automatic = {}; // no frame of the previous mode before the next scoped poll
        measurement.autoEta = {};
        clearAutoBodyReturn();
        productSnapshotViewMode = 255u;
        displayedMeasureMode = mode;
        ++measureFileModeRevision;
        setMeasureFilePresentation (0);
        clearMeasureTransientPresentation (true);
        resized();
        repaint();
    }
    std::uint8_t displayedMeasureMode = 0, measureFileBoundMode = 0;
    std::uint64_t measureFileModeRevision = 0, measureFileModeBoundToken = 0;
    KirinMeasureSoundView measureSoundSnapshot {}, lastAcceptedSoundPlot {};
    juce::String measureSoundMissing;
    juce::String measureStatusCaption, measureLiveSummary;
    std::uint64_t lastSoundToken {}, lastSoundEpoch {}, lastSoundGeneration {};
    bool showingFinishedSound {}, lastSoundSaved {}, stoppedFamilyMissing {};
    juce::String lastSoundNumbers, lastSoundTime;
    Button measureButton { "MEASURE", true }, measureAuto { "AUTO", true };
    Button measureSound { "SOUND", true }, measureSignal { "SIGNAL", true };
    Button measureAbA { "A", true }, measureAbB { "B", true }, measureAbViewButton { "A | B", true };
    KirinMeasureAbView measureAbData {};
    std::uint64_t measureAbToken {}, measureAbMenuRevision { 1 };
    std::uint8_t measureAbStatus { KIRIN_MEASURE_AB_UNAVAILABLE };
    bool measureAbControlsReady {}, measureAbPresented {}, measureDisclosureBlocked {}, measureAbNeedsOverflow {};
    bool measureAbSelected() const noexcept { return measureAbViewButton.getToggleState(); }
    bool hasMeasureAbSelection() const noexcept
    {
        return measureAbStatus == KIRIN_MEASURE_AB_READY
            || measureAbStatus == KIRIN_MEASURE_AB_DIFFERENT_PLAN
            || measureAbStatus == KIRIN_MEASURE_AB_NO_CURVE
            || measureAbStatus == KIRIN_MEASURE_AB_TOO_MANY_POINTS;
    }
    bool canPinMeasureAb() const noexcept
    {
        return ! measureAbSelected() && measureAbToken != 0
            && (measureAbData.current_count != 0 || measureAbData.current_harmonics.measured_mask != 0);
    }
    void pinMeasureAb (std::uint8_t slot)
    {
        if (measureResponsePresented() && ! measureDisclosureBlocked && canPinMeasureAb() && onMeasureAbPin)
            onMeasureAbPin (measureAbToken, slot);
        else changedMeasureChoice();
    }
    Button preTestSignal { "", true };
    std::uint64_t preTestSignalGeneration = 0, preStopPressed = 0;
    bool layoutPreTestSignal (juce::Rectangle<int> besideTitle, juce::Rectangle<int> fallback)
    {
        const bool active = preTestSignalGeneration != 0 && ! captureFrame;
        const bool inHeader = active && besideTitle.getWidth() >= 146;
        if (active)
        {
            auto where = inHeader ? besideTitle.reduced (1, 2) : fallback.reduced (4).removeFromTop (24);
            preTestSignal.setBounds (where.removeFromLeft (juce::jmin (190, where.getWidth())));
            preTestSignal.setPresentationContext (presentationContext());
            preTestSignal.toFront (false);
        }
        preTestSignal.setVisible (active);
        return inHeader;
    }

    Button signalStart { "Start", false }, signalStop { "Stop", false };
    std::uint64_t signalGeneration {};
    struct SignalPress { std::uint64_t generation {}, revision {}; };
    SignalPress startPress;
    void attachSignalAction (Button& button, bool start)
    {
        addChildComponent (button);
        button.setComponentID (start ? "measure-signal-start" : "measure-signal-stop");
        const auto initialReason = i18n::tr (measure_face::MeasureLayout::startBlockText ("BLOCKED ADMISSION"));
        button.setTooltip (start ? initialReason : i18n::tr ("Stop SIGNAL measurement"));
        if (start) {
            button.setDescription (initialReason);
            button.setTitle (initialReason);
        }
        ::hypha::unavailable::set (button, false, start ? initialReason : i18n::tr ("SIGNAL measurement is not ready"));
        button.onStateChange = [this, &button, start]
        {
            if (! start) noteStopPress (button, signalStopHeld);
            else if (button.isDown()) startPress = { signalGeneration, measureFileModeRevision };
        };
        button.onClick = [this, start]
        {
            if (! start) { sendStop (signalStopHeld); return; }
            // Keyboard and accessibility activation can arrive without a mouse-down.
            const auto offered = startPress.generation != 0 ? startPress : SignalPress { signalGeneration, measureFileModeRevision };
            startPress = {};
            if (openDeviceBufferChoice (signalStart)) return;
            if (signalStart.isEnabled() && onSignalRequest && measureResponsePresented() && ! measureDisclosureBlocked)
                onSignalRequest (true, offered.generation, offered.revision);
            else changedMeasureChoice();
        };
    }
    void layoutSignalActions (juce::Rectangle<int> body, bool available)
    {
        updateResultsRoom(), layoutPlanControls (body, available);
        auto row = body.reduced (8).removeFromTop (26);
        const auto width = measure_face::signalActionWidth (row.getWidth()) / 2;
        const auto choice = juce::jmin (row.getWidth() - measure_face::modeControlWidth (row.getWidth()), 8 + measure_face::signalButtonWidth (presentationContext(), i18n::tr (measure_face::chooseDeviceBufferLabel), width * 2));
        for (auto* button : { &signalStart, &signalStop })
        {
            button->setPresentationContext (presentationContext());
            const bool asks = deviceBufferAsked(); // its button takes Stop's room: nothing can be running
            button->setBounds (row.removeFromLeft (asks && button == &signalStart ? choice : width).reduced (1, 0));
            button->setVisible (available && measureResponsePresented() && ! measureDisclosureBlocked
                && (button == &signalStop ? ! asks : ! hasSelectedPlan()));
        }
        layoutAskControls (body);
    }

    Button measureFileButton { "Save result", true };
    std::uint64_t measureFileToken {}, savedAutoFilePresentation {};
    bool measureFileControlReady {}; // Save result made
    // Compact results share the pager strip so the controls and their guidance
    // keep the full action row above the plot.
    bool compactAutoSave (juce::Rectangle<int> body) const
    {
        const auto w = body.reduced (8).getWidth();
        return autoPresented() && acceptsMeasureFilePresentation (measureFileToken)
            && w - measure_face::modeControlWidth (w) < 440 && resultPages (body) > 1;
    }
    void layoutMeasureFile (juce::Rectangle<int> body, bool available)
    {
        // The question before the second press stands alone, so its layout runs last.
        const juce::ScopeGuard viewPlaced { [this, body, available] { layoutResultsButton (body, available); layoutAskControls (body); } };
        if (! measureFileControlReady) return; // "View results" is placed either way
        auto row = body.reduced (8).removeFromTop (26);
        if (measureResponsePresented())
        {
            const auto& signal = measurement.signal;
            const auto layout = measure_face::MeasureLayout (measureContent (body));
            const auto signalLayout = signal.selection.usable() && signal.viewingPlan && ! measureAbSelected()
                ? layout.compactSelectedSignalPlan() : layout;
            const auto slots = measure_face::signalDoneControls (body, signalLayout, presentationContext(),
                                                               measureAbPresented, false, measurement.resultsRoom);
            const auto box = slots.headerWidth != 0 ? signalLayout.header.withTrimmedLeft (
                signalLayout.header.getWidth() - slots.headerWidth) : row.withX (row.getX() + slots.saveX).withWidth (slots.saveWidth);
            measureFileButton.setPrimary (true);
            measureFileButton.removeColour (juce::TextButton::textColourOffId);
            measureFileButton.setButtonText ("Save result");
            measureFileButton.setBounds (box.reduced (1, 1));
            measureFileButton.setPresentationContext (presentationContext());
            constexpr auto scope = "Save this SIGNAL result for Kirin OS. No audio is saved.";
            measureFileButton.setTooltip (scope);
            measureFileButton.setTitle (i18n::tr (scope));
            measureFileButton.setVisible (available && ! box.isEmpty() && acceptsMeasureFilePresentation (measureFileToken));
            repeatPlan.setPrimary (! measureFileButton.isVisible());
            return;
        }
        const auto spare = row.getWidth() - measure_face::modeControlWidth (row.getWidth());
        const bool autoResult = displayedMeasureMode == 0;
        const bool compact = compactAutoSave (body);
        const auto autoTop = measure_face::AutoActionStrip (row.withWidth (spare), true, measurement.resultsRoom, measurement.autoRunExtra).save;
        const bool fits = autoResult ? !autoTop.isEmpty() || compact : displayedMeasureMode == 1u ? spare >= 84 : row.getWidth() >= 442;
        auto box = (autoResult ? autoTop : row.withWidth (juce::jlimit (0, 105, spare))).reduced (1, 0);
        if (compact)
        {
            const auto layout = measure_face::MeasureLayout (measureContent (body))
                                    .inventory (measurement.automatic.rows.size());
            auto strip = measure_face::autoPagerStrip (layout, true);
            strip.removeFromRight (54);
            box = strip.reduced (1, 1);
        }
        const bool presented = available && fits && acceptsMeasureFilePresentation (measureFileToken);
        const bool saved = autoResult && presented && savedAutoFilePresentation == measureFileToken;
        const bool savePrimary = autoResult && presented && ! measurement.active() && ! saved;
        measureFileButton.setPrimary (! autoResult || savePrimary);
        if (autoResult) runAuto.setPrimary (! savePrimary);
        if (savePrimary) measureFileButton.setColour (juce::TextButton::textColourOffId, juce::Colour { 0xffedcf96 });
        else measureFileButton.removeColour (juce::TextButton::textColourOffId);
        measureFileButton.setBounds (box);
        measureFileButton.setPresentationContext (presentationContext());
        // Beside the pager in a narrow right column the short word is whole; the long one is not.
        measureFileButton.setButtonText (saved ? "Saved" : compact
            && measure_face::signalButtonWidth (presentationContext(), "Save result", 0) > box.getWidth() + 6
            ? "Save" : "Save result");
        const auto saveScope = saved ? "Saved. Press to save another copy."
                          : autoResult ? "Save this AUTO result as JSON and CSV. No audio is saved."
                          : displayedMeasureMode == 1u ? "Save PRE and POST loudness (LUFS-M) and their difference (LU) from the same 400 ms. No audio or LEVEL session values are saved."
                                                       : "Save this SIGNAL result for Kirin OS. No audio is saved.";
        measureFileButton.setTooltip (saveScope);
        measureFileButton.setTitle (i18n::tr (saveScope));
        measureFileButton.setVisible (presented);
    }
#include "HyphaObservatoryMeasureAbLayoutPart.h"
    void paintMeasureBody (juce::Graphics& g, juce::Rectangle<int> area)
    {
        measure_face::paint (g, area, measureSound.getToggleState(),
                             measureSignal.getToggleState(), presentationContext(),
                             measureSound.getToggleState() ? measureLiveSummary : measureStatusCaption,
                             measureSoundSnapshot, measureSoundMissing,
                             &measureAbData, measureAbStatus, measureAbSelected(), measureDisclosureBlocked,
                             displayedMeasureMode == 0 || measureResponsePresented()
                                 ? acceptsMeasureFilePresentation (measureFileToken) : measureFileToken != 0,
                             lastSoundTime, &measurement, measureAbPresented);
    }
