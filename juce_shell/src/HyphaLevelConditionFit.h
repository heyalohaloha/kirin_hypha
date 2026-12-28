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
    if (! available && ! stalled && reason == KIRIN_COMPARISON_REASON_NONE)
    {
        const juce::String next ("Play PRE + POST");
        if (text_style::shownWidth (font, next) <= static_cast<float> (width)) return next;
    }
    const auto brief = statusText (state, reason, stalled);
    if (brief.isNotEmpty() && text_style::shownWidth (font, brief) <= static_cast<float> (width)) return brief;
    // statusText itself is often a full sentence. Keep a short translated condition, not a clipped half sentence.
    if ((stalled || reason == KIRIN_COMPARISON_REASON_STALE) && state == KIRIN_COMPARISON_STATE_HOLDING)
        return "Held / waiting";
    if (stalled && (reason == KIRIN_COMPARISON_REASON_NONE || reason == KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT
        || reason == KIRIN_COMPARISON_REASON_STALE)) return "Meter stopped";
    switch (reason)
    {
        case KIRIN_COMPARISON_REASON_NONE:
            return available && state == KIRIN_COMPARISON_STATE_ACTIVE ? "Live match" : "No matched data";
        case KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT: return "Matching audio";
        case KIRIN_COMPARISON_REASON_JOIN_STALLED: return "Time mismatch: check path";
        case KIRIN_COMPARISON_REASON_STALE: return "PRE delayed";
        case KIRIN_COMPARISON_REASON_LOCAL_INACTIVE: return "POST stopped";
        case host_availability::postBypassedReason: return "Enable POST";
        case KIRIN_COMPARISON_REASON_PRE_BYPASSED: return "Enable PRE";
        case KIRIN_COMPARISON_REASON_PRE_INACTIVE: return "Check PRE";
        case KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH: return "Match bus layout";
        case KIRIN_COMPARISON_REASON_LAYOUT_UNKNOWN: return "PRE layout unknown";
        case KIRIN_COMPARISON_REASON_AUDITION_ACTIVE: return "Return to A";
        case KIRIN_COMPARISON_REASON_UNSUPPORTED_VIEW: return "Choose another view";
        case KIRIN_COMPARISON_REASON_UNSUPPORTED_METRIC: return "Choose another metric";
        case KIRIN_COMPARISON_REASON_NO_PAIR: return "Select PRE";
        default: return "No matched data";
    }
}
}
