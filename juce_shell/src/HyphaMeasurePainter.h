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

// One geometry for paint and hit targets. Compact AUTO can keep the tabs
// and a full Run label while Stop retains its own target.
struct AutoActionStrip
{
    juce::Rectangle<int> run, stop, save, help;
    explicit AutoActionStrip (juce::Rectangle<int> row, bool saved) noexcept
    {
        const auto w = row.getWidth();
        const int stopWidth = w < 180 ? 44 : 52;
        run = row.removeFromLeft (juce::jmin (w < 440 ? 128 : 146, juce::jmax (0, w - stopWidth)));
        stop = row.removeFromLeft (stopWidth);
        if (saved && w >= 440) save = row.removeFromLeft (102);
        help = row.reduced (3, 0);
    }
};
inline juce::Rectangle<int> autoPagerStrip (const MeasureLayout& layout, bool compactSave) noexcept
{
    const auto width = compactSave ? juce::jmax (layout.rail.getWidth(), layout.compactInventory ? 128 : 154)
                                  : layout.rail.getWidth();
    return layout.controls.withRight (layout.rail.getRight()).withLeft (
        juce::jmax (layout.controls.getX(), layout.rail.getRight() - width));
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
