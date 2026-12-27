#pragma once

#include "../src/HyphaCaptureHistoryPainter.h"
#include "../src/HyphaClipCountLayout.h"

// CLIP の回数は 5 桁でも 7 桁でも枠の中に収まる（2 行に分け、細い時だけ 38.3k の形）。
template <typename Check>
void checkClipCountLayout (const Check& check)
{
    namespace clip = hypha::clip_count;
    const juce::Font font (13.0f);
    for (const auto value : { std::uint64_t { 38351u }, std::uint64_t { 9'999'999u } })
    {
        const auto full = "R " + juce::String (std::to_string (value));
        const int needed = (int) std::ceil (hypha::tabularTextWidth (font, full));
        check (clip::fitted (font, "R ", value, needed) == full, "CLIP keeps every digit when it fits");
        check (clip::rows (font, value, value, needed - 1) == 2, "CLIP splits L and R when the pair does not fit");
        check (clip::rows (font, value, value, needed + 2) == 1, "CLIP stays on one row when the pair fits");
        const auto narrow = clip::fitted (font, "R ", value, needed - 1);
        check (hypha::tabularTextWidth (font, narrow) <= (float) needed - 1.0f, "short CLIP text stays in the frame");
    }
    check (clip::shortText (38338u) == "38.3k" && clip::shortText (9'999'999u) == "10.0M"
               && clip::shortText (9999u) == "9999", "short CLIP form");
    using hypha::capture_history::loudnessTop;
    check (loudnessTop (-9.0, -200.0) == -6.0 && loudnessTop (-1.0, -200.0) == 0.0, "scale top stays at or below 0");
    check (loudnessTop (8.6, 8.6) == 12.0 && loudnessTop (-9.0, 0.4) == 6.0, "scale top opens above 0 LUFS");
}
