// Included inside HyphaObservatoryView; used by the editor's message thread.
public:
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
        repaint();
    }
    bool measureSoundSelected() const noexcept
    {
        return selectedDomain == Domain::measure && measureSound.getToggleState();
    }
    bool measureResponsePresented() const noexcept
    {
        return selectedDomain == Domain::measure && measureSignal.getToggleState()
            && role == Role::post && ! recordDisplayShowing();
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
            measureAbViewButton.onClick = [this] { resized(); repaint(); };
        }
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
        measureAbPresented = false;
        measureAbToken = 0;
        measureAbStatus = KIRIN_MEASURE_AB_UNAVAILABLE;
        measureAbData.a_count = measureAbData.b_count = measureAbData.current_count = 0;
        measureAbData.current_harmonics = measureAbData.a_harmonics = measureAbData.b_harmonics = {};
        measureAbViewButton.setToggleState (false, juce::dontSendNotification);
        for (auto* button : { &measureAbA, &measureAbB, &measureAbViewButton })
            button->setVisible (false);
    }
    std::function<void (std::uint64_t, std::uint8_t)> onMeasureAbPin;

    bool measureFilePresented() const noexcept
    {
        return selectedDomain == Domain::measure && role == Role::post && ! recordDisplayShowing();
    }
    std::uint64_t measureFileOverflowToken() const noexcept
    {
        return measureFilePresented() && ! measureFileButton.isVisible() ? measureFileToken : 0;
    }
    void setMeasureFilePresentation (std::uint64_t presented)
    {
        if (measureFileToken == presented) return;
        measureFileToken = presented;
        if (! measureFileControlReady)
        {
            measureFileControlReady = true;
            measureFileButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
            addChildComponent (measureFileButton);
            measureFileButton.setComponentID ("measure-save-result");
            measureFileButton.onClick = [this]
            {
                if (measureFilePresented() && measureFileToken != 0 && onMeasureSaveFile)
                    onMeasureSaveFile (measureFileToken);
            };
        }
        resized();
    }
    std::function<void (std::uint64_t)> onMeasureSaveFile;

    void setMeasureSound (const KirinMeasureSoundView& sound, juce::String missing)
    {
        if (sound.count == 0 && measureSoundSnapshot.count == 0 && missing == measureSoundMissing)
            return;
        measureSoundSnapshot = sound;
        measureSoundMissing = std::move (missing);
        if (measureSoundSelected()) repaint();
    }
private:
// In-class members of HyphaObservatoryView; retain the existing controls.
    KirinMeasureSoundView measureSoundSnapshot {};
    juce::String measureSoundMissing;
    juce::String measureStatusCaption { "STATE UNKNOWN" };
    Button measureButton { "MEASURE", true }, measureAuto { "AUTO", true };
    Button measureSound { "SOUND", true }, measureSignal { "SIGNAL", true };
    Button measureAbA { "A", true }, measureAbB { "B", true }, measureAbViewButton { "A | B", true };
    KirinMeasureAbView measureAbData {};
    std::uint64_t measureAbToken {};
    std::uint8_t measureAbStatus { KIRIN_MEASURE_AB_UNAVAILABLE };
    bool measureAbControlsReady {}, measureAbPresented {}, measureDisclosureBlocked {};
    bool measureAbSelected() const noexcept { return measureAbViewButton.getToggleState(); }
    void pinMeasureAb (std::uint8_t slot)
    {
        if (measureResponsePresented() && ! measureAbSelected()
            && measureAbToken != 0 && (measureAbData.current_count != 0 || measureAbData.current_harmonics.measured_mask != 0) && onMeasureAbPin)
            onMeasureAbPin (measureAbToken, slot);
    }
    Button measureFileButton { "Save result", true };
    std::uint64_t measureFileToken {};
    bool measureFileControlReady {};
    void layoutMeasureFile (juce::Rectangle<int> body, bool available)
    {
        if (! measureFileControlReady) return;
        auto row = body.reduced (8).removeFromTop (26);
        const bool fits = row.getWidth() >= 442;
        measureFileButton.setBounds (row.removeFromLeft (105).reduced (1, 0));
        measureFileButton.setVisible (available && fits && measureFilePresented() && measureFileToken != 0);
    }
    void layoutMeasureAb (juce::Rectangle<int> body, bool available)
    {
        if (! measureAbControlsReady) return;
        const bool visible = available && measureResponsePresented() && measureAbPresented;
        auto row = body.reduced (8).removeFromTop (26);
        row.removeFromRight (measure_face::modeControlWidth (row.getWidth()));
        const bool compact = row.getWidth() < 116;
        const int compareWidth = compact ? 44 : 50;
        const int pinWidth = compact ? 27 : 32;
        const bool fits = row.getWidth() >= compareWidth + 2 * pinWidth;
        row = row.removeFromRight (juce::jmin (122, row.getWidth()));
        measureAbViewButton.setBounds (row.removeFromRight (compareWidth).reduced (1, 0));
        measureAbB.setBounds (row.removeFromRight (pinWidth).reduced (1, 0));
        measureAbA.setBounds (row.removeFromRight (pinWidth).reduced (1, 0));
        const bool haveSelection = measureAbStatus == KIRIN_MEASURE_AB_READY
            || measureAbStatus == KIRIN_MEASURE_AB_DIFFERENT_PLAN
            || measureAbStatus == KIRIN_MEASURE_AB_NO_CURVE
            || measureAbStatus == KIRIN_MEASURE_AB_TOO_MANY_POINTS;
        measureAbViewButton.setVisible (visible && fits && haveSelection);
        if (! haveSelection)
            measureAbViewButton.setToggleState (false, juce::dontSendNotification);
        const bool pin = visible && fits && measureAbToken != 0 && (measureAbData.current_count != 0 || measureAbData.current_harmonics.measured_mask != 0)
            && ! measureAbSelected();
        measureAbA.setVisible (pin);
        measureAbB.setVisible (pin);
    }
    void paintMeasureBody (juce::Graphics& g, juce::Rectangle<int> area)
    {
        measure_face::paint (g, area, measureSound.getToggleState(),
                             measureSignal.getToggleState(), presentationContext(), measureStatusCaption,
                             measureSoundSnapshot, measureSoundMissing,
                             &measureAbData, measureAbStatus, measureAbSelected(), measureDisclosureBlocked);
    }
