// Included in observatory::View; this holds only the last accepted SOUND display.
// An offer always requires the current processor token, matching meter epoch and generation.
    void invalidateFinishedSound() noexcept
    {
        lastSoundToken = 0;
        lastAcceptedSoundPlot = {};
        lastSoundSaved = false;
        showingFinishedSound = false;
    }
    void resumeSound() noexcept
    {
        if (showingFinishedSound) invalidateFinishedSound();
    }
    void rememberSoundResult (std::uint64_t token, const juce::String& numbers,
                              const juce::String& time, const KirinMeterSession& meter,
                              const KirinMeasureSoundView& acceptedPlot = {})
    {
        if (lastSoundToken != token)
        {
            lastSoundSaved = false;
            if (lastSoundTime != time) repaint (bodyArea);
        }
        showingFinishedSound = false;
        lastSoundToken = token;
        lastSoundNumbers = numbers;
        lastAcceptedSoundPlot = acceptedPlot.count <= KIRIN_MEASURE_SOUND_POINTS ? acceptedPlot : KirinMeasureSoundView {};
        lastSoundTime = time;
        lastSoundEpoch = meter.measurement_epoch;
        lastSoundGeneration = meter.generation;
        refreshResultRecord();
    }
    void markFinishedSoundSaved (std::uint64_t token) noexcept
    {
        if (token != 0 && token == lastSoundToken) lastSoundSaved = true;
    }
    bool showFinishedSound (std::uint64_t token, const KirinMeterSession& meter)
    {
        if (token == 0 || lastSoundToken != token || lastSoundEpoch != meter.measurement_epoch
            || lastSoundGeneration != meter.generation || displayedMeasureMode != 1u) return false;
        showingFinishedSound = true;
        setMeasureFilePresentation (token);
        setMeasureSound (lastAcceptedSoundPlot, "Measurement complete at " + lastSoundTime + ". Play to measure again", lastSoundNumbers);
        refreshResultRecord();
        return true;
    }
