// Included inside HyphaObservatoryView; used by the editor's message thread.
public:
    void setMeasureStatusCaption (juce::String caption)
    {
        if (caption == measureStatusCaption) return;
        measureStatusCaption = std::move (caption);
        repaint();
    }
    bool measureSoundSelected() const noexcept
    {
        return selectedDomain == Domain::measure && measureSound.getToggleState();
    }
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
    void paintMeasureBody (juce::Graphics& g, juce::Rectangle<int> area)
    {
        measure_face::paint (g, area, measureSound.getToggleState(),
                             measureSignal.getToggleState(), presentationContext(), measureStatusCaption,
                             measureSoundSnapshot, measureSoundMissing);
    }
