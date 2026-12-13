#pragma once
#include <cstdint>
#include <juce_gui_basics/juce_gui_basics.h>
#include "kirin_hypha_measure_display_ffi.h"
#include "HyphaPresentationContext.h"
#include "measure/MeasureLayout.h"

namespace hypha::measure_face
{
enum class Mode { automatic, sound, signal };
constexpr Mode selectedMode (bool sound, bool signal) noexcept
{
    return sound ? Mode::sound : signal ? Mode::signal : Mode::automatic;
}

inline int modeControlWidth (int available) noexcept
{
    return juce::jmin (available, available < 326 ? 144 : 210);
}

inline int signalActionWidth (int available) noexcept
{
    return juce::jmin (124, available - modeControlWidth (available));
}

void attachControls (juce::Component&, juce::TextButton&, juce::TextButton&, juce::TextButton&);
void layoutControls (juce::Rectangle<int>, bool, juce::TextButton&, juce::TextButton&, juce::TextButton&);
void paint (juce::Graphics&, juce::Rectangle<int>, bool sound, bool signal,
            const presentation::Context&, const juce::String& caption,
            const KirinMeasureSoundView&, const juce::String& soundMissing,
            const KirinMeasureAbView* = nullptr, std::uint8_t abStatus = KIRIN_MEASURE_AB_UNAVAILABLE,
            bool compare = false, bool disclosureBlocked = false, bool resultCanBeSaved = false,
            const juce::String& soundTime = {}, const MeasurePresentation* = nullptr);
}
