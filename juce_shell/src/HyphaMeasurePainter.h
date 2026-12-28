#pragma once
#include "measure/DeviceBufferPrompt.h"
#include "signal/MeasureAdmissionFeedback.h"
#include "measure/AutoNarrowChoice.h"
#include "measure/MeasuredChannel.h"
#include <cstdint>
#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>
#include "kirin_hypha_measure_display_ffi.h"
#include "HyphaPresentationContext.h"
#include "measure/MeasureLayout.h"
#include "measure/SignalDoneGeometry.h"
#include "measure/ResultSheet.h"
#include "measure/AutoEndCopy.h"
#include "measure/MeasureTwoPress.h"
#include "HyphaTextStyle.h"
namespace hypha::measure_face
{
enum class Mode { automatic, sound, signal };
constexpr Mode selectedMode (bool sound, bool signal) noexcept
{
    return sound ? Mode::sound : signal ? Mode::signal : Mode::automatic;
}

inline int modeControlWidth (int available) noexcept
{
    // Grow the tabs only out of additional room. A one-pixel wider panel
    // must not consume the existing AUTO action row's 180 px (128 Run + 52 Stop).
    const auto tabWidth = juce::jlimit (144, 210, available - 180);
    return juce::jmin (available, tabWidth);
}

inline int signalActionWidth (int available) noexcept
{
    return juce::jmin (124, available - modeControlWidth (available));
}

// Both placement and the painted heading reserve this slot. The button
// moves horizontally into the header; it never overlays the heading.
inline bool signalPlanUsesHeader (int available) noexcept
{
    return available - modeControlWidth (available) - signalActionWidth (available) < 64;
}
inline constexpr int signalPlanHeaderWidth = 96;
inline Box signalPlanAction (Box body, const MeasureLayout& layout) noexcept
{
    auto strip = body.reduced (8).removeFromTop (26);
    if (signalPlanUsesHeader (strip.getWidth())) return layout.header.withLeft (
        juce::jmax (layout.header.getX(), layout.header.getRight() - signalPlanHeaderWidth));
    const auto occupied = signalActionWidth (strip.getWidth());
    strip.removeFromRight (modeControlWidth (strip.getWidth()));
    strip.removeFromLeft (occupied);
    return strip.removeFromLeft (juce::jmin (signalPlanHeaderWidth, strip.getWidth()));
}
inline int signalButtonWidth (const presentation::Context& context, const juce::String& text, int minimum)
{
    // Observatory Button uses the shell action face and a 3 px text inset.
    const auto face = labelFont (context, typography::TextRole::action);
    return juce::jmax (minimum, int (std::ceil (text_style::shownWidth (face, text))) + 12);
}
inline SignalDoneSlots signalDoneControls (Box body, const MeasureLayout& layout,
                                           const presentation::Context& context, bool compare, bool showPlan, int resultsRoom = 0)
{
    const auto w = body.reduced (8).getWidth();
    return signalDoneSlots (w, modeControlWidth (w), signalActionWidth (w), compare ? 122 : 0,
                            layout.header.getWidth(), signalButtonWidth (context, "Save result", 105) + resultsRoom,
                            signalButtonWidth (context, "PLAN", 68), showPlan);
}
inline Box signalPlanHeading (const MeasureLayout& layout, int reserved) noexcept
{
    return layout.header.withTrimmedRight (reserved > 0 ? juce::jmin (layout.header.getWidth(), reserved + 4) : 0);
}

// One geometry for paint and hit targets. Compact AUTO can keep the tabs
// and a full Run label while Stop retains its own target.
struct AutoActionStrip
{
    juce::Rectangle<int> run, stop, save, view, help;
    explicit AutoActionStrip (juce::Rectangle<int> row, bool saved, int viewRoom = 0, int runExtra = 0) noexcept
    {
        const auto w = row.getWidth();
        const int stopWidth = w < 180 ? 44 : 52;
        run = row.removeFromLeft (juce::jmin (w < 440 ? 128 : 146, juce::jmax (0, w - stopWidth)));
        stop = row.removeFromLeft (stopWidth);
        row.removeFromLeft (runExtra); // a longer word before them moves the rest along
        if (saved && w >= 440) save = row.removeFromLeft (102);
        if (viewRoom > 0) view = row.removeFromLeft (juce::jmin (viewRoom, row.getWidth()));
        help = row.reduced (3, 0);
    }
};
inline juce::Rectangle<int> autoPagerStrip (const MeasureLayout& layout, bool compactSave) noexcept
{
    // Never wider than the right column, except on the smallest panel where that column is narrower than 128 px.
    const auto width = compactSave && layout.compactInventory ? juce::jmax (layout.rail.getWidth(), 128)
                                                              : layout.rail.getWidth();
    return layout.controls.withRight (layout.rail.getRight()).withLeft (
        juce::jmax (layout.controls.getX(), layout.rail.getRight() - width));
}
// AUTO with Start unavailable: the reason is drawn in the action row when it fits there. When it does not,
// it gets its own band under that row, as tall as its wrapped text, and the content below moves down.
// Returns that band's height in px (0 when the action row is enough). Shared by paint and layout.
int autoReasonBand (const presentation::Context&, const MeasurePresentation&, juce::Rectangle<int> body, bool resultCanBeSaved);
// The large SOUND figure; false leaves the small plot and its own words in place.
bool paintSoundHero (juce::Graphics&, juce::Rectangle<int> area, const presentation::Context&, const KirinMeasureSoundView&, const juce::String& status,
                     const juce::String& caption);
bool paintSignalPresentation (juce::Graphics&, Box body, Box content, const presentation::Context&,
                              const juce::String&, const KirinMeasureAbView*, const MeasurePresentation&,
                              bool resultCanBeSaved, int savedSignalHeader);
void attachControls (juce::Component&, juce::TextButton&, juce::TextButton&, juce::TextButton&);
void layoutControls (juce::Rectangle<int>, bool, juce::TextButton&, juce::TextButton&, juce::TextButton&);
void paint (juce::Graphics&, juce::Rectangle<int>, bool sound, bool signal,
            const presentation::Context&, const juce::String& caption,
            const KirinMeasureSoundView&, const juce::String& soundMissing,
            const KirinMeasureAbView* = nullptr, std::uint8_t abStatus = KIRIN_MEASURE_AB_UNAVAILABLE,
            bool compare = false, bool disclosureBlocked = false, bool resultCanBeSaved = false,
            const juce::String& soundTime = {}, const MeasurePresentation* = nullptr, bool signalAbActions = false);
}
