#include "measure/MeasureActions.h"
// Included inside HyphaObservatoryView; used by the editor's message thread.
public:
    void restoreMeasureMode (std::uint8_t mode)
    {
        if (role != Role::post || mode > 2u || displayedMeasureMode == mode) return;
        auto& button = mode == 1u ? measureSound : mode == 2u ? measureSignal : measureAuto;
        button.setToggleState (true, juce::dontSendNotification);
        adoptMeasureMode (mode);
    }
    std::function<void (std::uint8_t)> onMeasureModeChanged;
    std::function<void (std::uint64_t)> onStopPreTestSignal;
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
                preTestSignal.onClick = [this] {
                    if (preTestSignalGeneration != 0 && onStopPreTestSignal)
                        onStopPreTestSignal (preTestSignalGeneration);
                };
            }
            preTestSignal.setButtonText (title);
            preTestSignal.setTitle (stop);
            preTestSignal.setTooltip (stop);
        }
        if (wasActive != (generation != 0)) resized();
    }

    std::function<void (bool, std::uint64_t, std::uint64_t)> onSignalRequest;
    void setSignalControls (std::uint64_t generation, bool ready, juce::String blocker = {})
    {
        controlBlock = std::move (blocker);
        signalGeneration = generation;
        signalReady = ready;
        refreshPlanControls();
        const auto why = measure_face::MeasureLayout::blockText (
            generation == 0 ? pathBlock : controlBlock);
        ::hypha::unavailable::set (signalStart, ready && generation != 0 && ! hasSelectedPlan(), why);
        ::hypha::unavailable::set (signalStop, generation != 0, why);
    }

    void setMeasureStatusCaption (juce::String caption)
    {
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
            clearMeasureTransientPresentation();
            setMeasureFilePresentation (0);
        }
        layoutSignalActions (bodyArea, ! blocked);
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
    bool measureResponsePresented() const noexcept
    {
        return measurePanelVisible() && measureSignal.getToggleState();
    }
    bool needsMeasureAbRefresh (std::uint64_t token) const noexcept
    {
        return ! measureAbPresented || measureAbToken != token;
    }
    void setMeasureAb (std::uint64_t token, const KirinMeasureAbView& data, std::uint8_t status)
    {
        if (! measureAbControlsReady)
        {
            measureAbControlsReady = true;
            for (auto* button : { &measureAbA, &measureAbB, &measureAbViewButton })
            {
                button->setMouseCursor (juce::MouseCursor::PointingHandCursor);
                addChildComponent (*button);
            }
            measureAbA.setComponentID ("measure-response-pin-a");
            measureAbB.setComponentID ("measure-response-pin-b");
            measureAbViewButton.setComponentID ("measure-response-ab");
            measureAbA.onClick = [this] { pinMeasureAb (KIRIN_MEASURE_AB_SLOT_A); };
            measureAbB.onClick = [this] { pinMeasureAb (KIRIN_MEASURE_AB_SLOT_B); };
            measureAbViewButton.setClickingTogglesState (true);
            measureAbViewButton.onClick = [this] { measureAbSelectionChanged(); };
        }
        ++measureAbMenuRevision;
        measureAbPresented = true;
        measureAbToken = token;
        measureAbData = data;
        measureAbStatus = status;
        resized();
        repaint();
    }
    void clearMeasureAbPresentation()
    {
        if (! measureAbPresented) return;
        ++measureAbMenuRevision;
        measureAbPresented = false;
        measureAbNeedsOverflow = false;
        measureAbToken = 0;
        measureAbStatus = KIRIN_MEASURE_AB_UNAVAILABLE;
        measureAbData.a_count = measureAbData.b_count = measureAbData.current_count = 0;
        measureAbData.current_harmonics = measureAbData.a_harmonics = measureAbData.b_harmonics = {};
        measureAbViewButton.setToggleState (false, juce::dontSendNotification);
        for (auto* button : { &measureAbA, &measureAbB, &measureAbViewButton })
            button->setVisible (false);
    }
    struct MeasureAbMenuOffer
    {
        std::uint64_t revision = 0;
        bool pin = false, compare = false, selected = false;
    };

    MeasureAbMenuOffer measureAbMenuOffer() const noexcept
    {
        if (! measureResponsePresented() || ! measureAbPresented || measureDisclosureBlocked
            || ! measureAbNeedsOverflow)
            return {};
        return { measureAbMenuRevision,
                 canPinMeasureAb() && ! measureAbA.isVisible() && ! measureAbB.isVisible(),
                 hasMeasureAbSelection() && ! measureAbViewButton.isVisible(),
                 measureAbSelected() };
    }

    void selectMeasureAbFromMenu (MeasureAbMenuOffer offered, std::uint8_t slot)
    {
        const auto current = measureAbMenuOffer();
        if (offered.revision != current.revision || offered.selected != current.selected) return;
        if (slot == 0 && offered.compare && current.compare)
        {
            measureAbViewButton.setToggleState (! current.selected, juce::dontSendNotification);
            measureAbSelectionChanged();
        }
        else if ((slot == KIRIN_MEASURE_AB_SLOT_A || slot == KIRIN_MEASURE_AB_SLOT_B)
                 && offered.pin && current.pin)
            pinMeasureAb (slot);
    }

    std::function<void (std::uint64_t, std::uint8_t)> onMeasureAbPin;

    bool measureFilePresented() const noexcept
    {
        const auto& a = measurement.automatic;
        return measurePanelVisible() && (displayedMeasureMode != 0 || (a.run && a.measured > 0 && a.fileToken))
            && ! measureDisclosureBlocked && ! measureAbSelected()
            && (displayedMeasureMode != 2 || ! hasSelectedPlan() || ! measurement.signal.viewingPlan);
    }
    std::uint64_t measureFileOverflowToken() const noexcept
    {
        return acceptsMeasureFilePresentation (measureFileToken) && ! measureFileButton.isVisible() ? measureFileToken : 0;
    }
    std::uint64_t measureFileModeGeneration() const noexcept { return measureFileModeRevision; }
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
        if (measureFileToken != 0) ++measureFileModeRevision;
        const bool replacing = presented != 0 && measureFileToken != 0;
        measureFileToken = presented;
        if (replacing && displayedMeasureMode != 0) return; // A rolling SOUND value does not change the layout.
        if (! measureFileControlReady)
        {
            measureFileControlReady = true;
            measureFileButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
            addChildComponent (measureFileButton);
            measureFileButton.setComponentID ("measure-save-result");
            measureFileButton.onClick = [this]
            {
                if (acceptsMeasureFilePresentation (measureFileToken) && onMeasureSaveFile)
                    onMeasureSaveFile (measureFileToken);
            };
        }
        resized();
    }
    std::function<void (std::uint64_t)> onMeasureSaveFile;
    std::function<void()> onMeasureAbViewChanged;

    void invalidateFinishedSound() noexcept
    {
        lastSoundToken = 0;
        showingFinishedSound = false;
    }
    void resumeSound() noexcept
    {
        if (showingFinishedSound) invalidateFinishedSound();
    }
    void rememberSoundResult (std::uint64_t token, const juce::String& numbers,
                              const juce::String& time, const KirinMeterSession& meter)
    {
        if (lastSoundToken != token && lastSoundTime != time) repaint (bodyArea);
        showingFinishedSound = false;
        lastSoundToken = token;
        lastSoundNumbers = numbers;
        lastSoundTime = time;
        lastSoundEpoch = meter.measurement_epoch;
        lastSoundGeneration = meter.generation;
    }
    bool showFinishedSound (std::uint64_t token, const KirinMeterSession& meter)
    {
        if (token == 0 || lastSoundToken != token || lastSoundEpoch != meter.measurement_epoch
            || lastSoundGeneration != meter.generation || displayedMeasureMode != 1u) return false;
        showingFinishedSound = true;
        setMeasureFilePresentation (token);
        setMeasureSound ({}, "Measurement complete at " + lastSoundTime + ". Play to measure again", lastSoundNumbers);
        return true;
    }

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
        measureSoundSnapshot = sound;
        measureSoundMissing = std::move (missing);
        measureLiveSummary = std::move (summary);
        if (measureLiveSelected()) repaint();
    }
private:
    void leaveMeasurePresentation()
    {
        clearMeasureTransientPresentation();
        setMeasureFilePresentation (0);
    }

    void measureAbSelectionChanged()
    {
        ++measureAbMenuRevision;
        ++measureFileModeRevision;
        setMeasureFilePresentation (0);
        if (onMeasureAbViewChanged) onMeasureAbViewChanged();
        resized();
        repaint();
    }

    void clearMeasureTransientPresentation()
    {
        measureSoundSnapshot = {};
        measureSoundMissing.clear();
        measureLiveSummary.clear();
        invalidateFinishedSound();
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
                adoptMeasureMode (mode);
                if (onMeasureModeChanged) onMeasureModeChanged (mode);
            };
    }

    void adoptMeasureMode (std::uint8_t mode)
    {
        displayedMeasureMode = mode;
        ++measureFileModeRevision;
        setMeasureFilePresentation (0);
        clearMeasureTransientPresentation();
        resized();
        repaint();
    }

    std::uint8_t displayedMeasureMode = 0, measureFileBoundMode = 0;
    std::uint64_t measureFileModeRevision = 0, measureFileModeBoundToken = 0;
    KirinMeasureSoundView measureSoundSnapshot {};
    juce::String measureSoundMissing;
    juce::String measureStatusCaption, measureLiveSummary;
    std::uint64_t lastSoundToken {}, lastSoundEpoch {}, lastSoundGeneration {};
    bool showingFinishedSound {};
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
    }
    Button preTestSignal { "", true };
    std::uint64_t preTestSignalGeneration = 0;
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
    SignalPress startPress, stopPress;
    void attachSignalAction (Button& button, bool start)
    {
        addChildComponent (button);
        button.setComponentID (start ? "measure-signal-start" : "measure-signal-stop");
        button.setTooltip (start ? "Start SIGNAL measurement" : "Stop SIGNAL measurement");
        ::hypha::unavailable::set (button, false, "SIGNAL measurement is not ready");
        button.onStateChange = [this, &button, start]
        {
            if (button.isDown())
                (start ? startPress : stopPress) = { signalGeneration, measureFileModeRevision };
        };
        button.onClick = [this, start]
        {
            auto& press = start ? startPress : stopPress;
            // Keyboard and accessibility activation can arrive without a mouse-down.
            const auto offered = press.generation != 0 ? press : SignalPress { signalGeneration, measureFileModeRevision };
            press = {};
            if ((start ? signalStart : signalStop).isEnabled() && onSignalRequest
                && measureResponsePresented() && ! measureDisclosureBlocked)
                onSignalRequest (start, offered.generation, offered.revision);
        };
    }
    void layoutSignalActions (juce::Rectangle<int> body, bool available)
    {
        layoutPlanControls (body, available);
        auto row = body.reduced (8).removeFromTop (26);
        const auto width = measure_face::signalActionWidth (row.getWidth()) / 2;
        for (auto* button : { &signalStart, &signalStop })
        {
            button->setPresentationContext (presentationContext());
            button->setBounds (row.removeFromLeft (width).reduced (1, 0));
            button->setVisible (available && measureResponsePresented() && ! measureDisclosureBlocked
                && (button == &signalStop || ! hasSelectedPlan()));
        }
    }

    Button measureFileButton { "Save result", true };
    std::uint64_t measureFileToken {};
    bool measureFileControlReady {};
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
        if (! measureFileControlReady) return;
        auto row = body.reduced (8).removeFromTop (26);
        if (measureResponsePresented()) row.removeFromLeft (measure_face::signalActionWidth (row.getWidth()));
        const auto spare = row.getWidth() - measure_face::modeControlWidth (row.getWidth());
        const bool autoResult = displayedMeasureMode == 0;
        const bool compact = compactAutoSave (body);
        const auto autoTop = measure_face::AutoActionStrip (row.withWidth (spare), true).save;
        const bool fits = autoResult ? !autoTop.isEmpty() || compact : displayedMeasureMode == 1u ? spare >= 84 : row.getWidth() >= 442;
        auto box = (autoResult ? autoTop : row.withWidth (juce::jlimit (0, 105, spare))).reduced (1, 0);
        if (compact)
        {
            const auto layout = measure_face::MeasureLayout (measure_face::MeasureLayout::content (body))
                                    .inventory (measurement.automatic.rows.size());
            auto strip = measure_face::autoPagerStrip (layout, true);
            strip.removeFromRight (54);
            box = strip.reduced (1, 1);
        }
        if (autoResult) measureFileButton.setColour (juce::TextButton::textColourOffId, juce::Colour { 0xffedcf96 });
        else measureFileButton.removeColour (juce::TextButton::textColourOffId);
        measureFileButton.setBounds (box);
        measureFileButton.setPresentationContext (presentationContext());
        measureFileButton.setTooltip (autoResult ? "Save AUTO as JSON and CSV" : displayedMeasureMode == 1u ? "Save the latest 400 ms as JSON" : "Save result");
        measureFileButton.setVisible (available && fits && acceptsMeasureFilePresentation (measureFileToken));
    }
    void layoutMeasureAb (juce::Rectangle<int> body, bool available)
    {
        if (! measureAbControlsReady) return;
        const bool visible = available && measureResponsePresented() && measureAbPresented;
        auto row = body.reduced (8).removeFromTop (26);
        const auto modes = measure_face::modeControlWidth (row.getWidth());
        row.removeFromLeft (measure_face::signalActionWidth (row.getWidth()));
        row.removeFromRight (modes);
        const bool compact = row.getWidth() < 116;
        const int compareWidth = compact ? 44 : 50;
        const int pinWidth = compact ? 27 : 32;
        const bool fits = row.getWidth() >= compareWidth + 2 * pinWidth;
        measureAbNeedsOverflow = visible && ! fits;
        row = row.removeFromRight (juce::jmin (122, row.getWidth()));
        measureAbViewButton.setBounds (row.removeFromRight (compareWidth).reduced (1, 0));
        measureAbB.setBounds (row.removeFromRight (pinWidth).reduced (1, 0));
        measureAbA.setBounds (row.removeFromRight (pinWidth).reduced (1, 0));
        const bool haveSelection = hasMeasureAbSelection();
        measureAbViewButton.setVisible (visible && fits && haveSelection);
        if (! haveSelection)
            measureAbViewButton.setToggleState (false, juce::dontSendNotification);
        const bool pin = visible && fits && canPinMeasureAb();
        measureAbA.setVisible (pin);
        measureAbB.setVisible (pin);
    }
    void paintMeasureBody (juce::Graphics& g, juce::Rectangle<int> area)
    {
        measure_face::paint (g, area, measureSound.getToggleState(),
                             measureSignal.getToggleState(), presentationContext(),
                             measureSound.getToggleState() ? measureLiveSummary : measureStatusCaption,
                             measureSoundSnapshot, measureSoundMissing,
                             &measureAbData, measureAbStatus, measureAbSelected(), measureDisclosureBlocked,
                             measureFileToken != 0, lastSoundTime, &measurement);
    }
