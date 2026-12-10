// Included inside HyphaObservatoryView; used by the editor's message thread.
public:
    void setMeasureStatusCaption (juce::String caption)
    {
        if (caption == measureStatusCaption) return;
        measureStatusCaption = std::move (caption);
        repaint();
    }
private:
// In-class members of HyphaObservatoryView; retain the existing controls.
    juce::String measureStatusCaption { "STATE UNKNOWN" };
    Button measureButton { "MEASURE", true }, measureAuto { "AUTO", true };
    Button measureSound { "SOUND", true }, measureSignal { "SIGNAL", true };
    void paintMeasureBody (juce::Graphics& g, juce::Rectangle<int> area)
    {
        measure_face::paint (g, area, measureSound.getToggleState(),
                             measureSignal.getToggleState(), measureStatusCaption);
    }
