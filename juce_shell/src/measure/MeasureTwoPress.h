#pragma once
#include "StepWords.h"
#include <algorithm>

// The two presses. Press 1 sends two quiet sounds. Then one question stands in the middle of
// the panel: did the master meter stay still? Press 2 answers it and the rest runs by itself.
namespace hypha::measure_face
{
enum class TwoPressFace { none, quiet, ask };
inline constexpr const char* confirmationNotReady = "Confirmation is not ready.\nWait with playback stopped.";
inline TwoPressFace twoPressFace (const MeasurePresentation& view, bool automatic)
{
    const auto words = stepWords (automatic ? view.automatic.status : view.signal.status);
    if (! automatic && ! view.signal.selection.usable()) return TwoPressFace::none;
    if (asksAfterQuiet (words)) return TwoPressFace::ask;
    if (! quietPilot (words)) return TwoPressFace::none;
    return TwoPressFace::quiet;
}
// The panel under the action row. Painter and buttons share these places.
inline juce::Rectangle<int> askPanel (juce::Rectangle<int> body) { return body.reduced (8).withTrimmedTop (32); }
struct AskBoxes
{
    juce::Rectangle<int> title, buttons, hint, figure;
    float titleSize = 14.0f, noteSize = 12.0f;
};
inline AskBoxes askBoxes (juce::Rectangle<int> panel)
{
    AskBoxes out;
    const bool large = panel.getHeight() >= 340 && panel.getWidth() >= 700;
    const bool medium = ! large && panel.getHeight() >= 190 && panel.getWidth() >= 420;
    out.titleSize = large ? 28.0f : medium ? 20.0f : 14.0f;
    out.noteSize = large ? 16.0f : medium ? 14.0f : 12.0f;
    const int title = large ? 44 : medium ? 32 : panel.getHeight() >= 112 ? 36 : 32;
    const int button = large ? 52 : medium ? 40 : 28;
    const int hint = large ? 28 : medium ? 24 : 32;
    const int gap = large ? 20 : medium ? 10 : 2;
    const int figure = large ? juce::jmin (170, panel.getHeight() - title - button - hint - gap * 5)
        : medium ? juce::jmin (90, panel.getHeight() - title - button - hint - gap * 5) : 0;
    const int shownFigure = figure >= 56 ? figure : 0;
    const int total = title + button + hint + gap * 2 + (shownFigure > 0 ? shownFigure + gap * 2 : 0);
    auto room = panel.reduced (8, 0).withSizeKeepingCentre (juce::jmax (0, panel.getWidth() - 16),
                                                            juce::jmin (total, panel.getHeight()));
    out.title = room.removeFromTop (title);
    room.removeFromTop (gap);
    out.buttons = room.removeFromTop (button);
    room.removeFromTop (gap);
    out.hint = room.removeFromTop (hint);
    if (shownFigure > 0)
    {
        room.removeFromTop (gap * 2);
        out.figure = room.removeFromTop (shownFigure)
                         .withSizeKeepingCentre (juce::jmin (large ? 560 : 420, panel.getWidth() - 16), shownFigure);
    }
    return out;
}
// Draws the quiet-sound wait or the question in place of the panel; false for any other state.
bool paintTwoPress (juce::Graphics&, const presentation::Context&, juce::Rectangle<int> panel,
                    const MeasurePresentation&, bool automatic);
}
