#pragma once
#include "MeasureAutoFaceContract.h"
#include "../src/HyphaTextStyle.h"
#include "../src/measure/AutoCurrentAndHistoricalView.h"
#include "../src/measure/SignalTerminalStatus.h" // global scope: MeasurePanelResultHistoryFixture.h is included inside hypha::tests

// Included beside MeasurePanelCheck. Only fixture messages: no native launch.
inline bool completeGuidanceAbove (
    const hypha::text_style::ShownTextLog& log, juce::String remaining,
    juce::Rectangle<int> frame, juce::Rectangle<int> strip)
{
    const auto normalize = [] (const juce::String& text) { return text.removeCharacters (" \r\n\t"); };
    remaining = normalize (remaining);
    if (remaining.isEmpty()) return false; // an empty expected sentence must not pass without paint
    const auto& words = log.texts();
    // Take the longest painted run that continues the sentence, in paint order. A short
    // header word such as "POST" must not consume the start of "POSTで、…".
    for (int last = -1; remaining.isNotEmpty();)
    {
        int best = -1, bestLength = 0;
        for (int i = last + 1; i < words.size(); ++i)
        {
            const auto part = normalize (words[i]);
            if (part.length() > bestLength && remaining.startsWith (part)) { best = i; bestLength = part.length(); }
        }
        if (best < 0) return false;
        const auto box = log.areas()[std::size_t (best)].getSmallestIntegerContainer();
        if (box.isEmpty() || ! frame.contains (box) || box.getBottom() > strip.getY()
            || log.hasOverwideLine (words[best])) return false;
        remaining = remaining.substring (bestLength);
        last = best;
    }
    return true;
}
