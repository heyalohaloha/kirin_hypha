#pragma once

#include "HyphaComparisonPresentation.h"
#include "HyphaTextStyle.h"

namespace hypha::comparison_presentation
{
// LEVEL's delta row says the condition with the next action when the sentence fits. At the
// smallest sizes the short reason is drawn whole instead of a cut sentence, so the cause stays
// readable at every size (12-18, CI 50114376988: the sentence was cut at 300 x 200).
inline juce::String fittingLevelCondition (const juce::Font& font, int width, uint8_t state, uint8_t reason,
                                           bool stalled, bool available)
{
    const auto sentence = levelCondition (state, reason, stalled, available);
    if (text_style::shownWidth (font, sentence) <= static_cast<float> (width)) return sentence;
    const auto brief = statusText (state, reason, stalled);
    return brief.isNotEmpty() ? brief : sentence;
}
}
