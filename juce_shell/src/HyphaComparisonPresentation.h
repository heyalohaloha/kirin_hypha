#pragma once

#include <juce_core/juce_core.h>

#include "kirin_hypha_ffi.h"
#include "HyphaHostAvailability.h"

namespace hypha::comparison_presentation
{
inline juce::String statusText (uint8_t state, uint8_t reason, bool meterStalled = false)
{
    if (meterStalled && (reason == KIRIN_COMPARISON_REASON_NONE
        || reason == KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT || reason == KIRIN_COMPARISON_REASON_STALE))
        return juce::CharPointer_UTF8 ("METER STOPPED — COMPARISON PAUSED");
    switch (reason)
    {
        case KIRIN_COMPARISON_REASON_NONE: return {};
        case KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT:
            return juce::CharPointer_UTF8 ("MATCHED PAIR — MEASURING");
        // No common PRE / POST window after 3 s. Do not promise that replay fixes it.
        case KIRIN_COMPARISON_REASON_JOIN_STALLED:
            return juce::CharPointer_UTF8 ("TIME UNMATCHED — CHECK PATH");
        case KIRIN_COMPARISON_REASON_STALE:
            return state == KIRIN_COMPARISON_STATE_HOLDING
                ? juce::CharPointer_UTF8 ("PRE DELAYED — PREVIOUS MATCHED Δ")
                : juce::CharPointer_UTF8 ("PRE UPDATE DELAYED — WAITING FOR MATCHED DATA");
        case KIRIN_COMPARISON_REASON_LOCAL_INACTIVE:
            return juce::CharPointer_UTF8 ("POST stopped (bypass or no playback)"); // bypass in some DAWs, or no audio
        case host_availability::postBypassedReason:
            return juce::CharPointer_UTF8 ("POST BYPASSED — ENABLE POST TO COMPARE");
        case KIRIN_COMPARISON_REASON_PRE_BYPASSED:
            return juce::CharPointer_UTF8 ("PRE IS OFF — ENABLE PRE TO COMPARE");
        case KIRIN_COMPARISON_REASON_PRE_INACTIVE:
            return juce::CharPointer_UTF8 ("PRE NOT RUNNING — CHECK PRE IS ENABLED");
        case KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH:
            return juce::CharPointer_UTF8 ("CHANNEL LAYOUTS DIFFER — MATCH PRE / POST BUS");
        case KIRIN_COMPARISON_REASON_LAYOUT_UNKNOWN:
            return juce::CharPointer_UTF8 ("PRE LAYOUT UNKNOWN — UPDATE OR REOPEN PRE");
        case KIRIN_COMPARISON_REASON_AUDITION_ACTIVE:
            return juce::CharPointer_UTF8 ("REFERENCE AUDITION — RETURN TO A TO COMPARE");
        case KIRIN_COMPARISON_REASON_UNSUPPORTED_VIEW:
            return juce::CharPointer_UTF8 ("VIEW CANNOT BE COMPARED — CHOOSE A SUPPORTED VIEW");
        case KIRIN_COMPARISON_REASON_UNSUPPORTED_METRIC:
            return juce::CharPointer_UTF8 ("METRIC CANNOT BE COMPARED — CHOOSE A SUPPORTED METRIC");
        case KIRIN_COMPARISON_REASON_NO_PAIR:
        default:
            return juce::CharPointer_UTF8 ("NO MATCHING PRE — SELECT A PRE");
    }
}

inline juce::String levelCondition (uint8_t state, uint8_t reason, bool stalled, bool available)
{
    if (stalled || reason == KIRIN_COMPARISON_REASON_STALE)
    {
        if (state == KIRIN_COMPARISON_STATE_HOLDING) return "Held comparison: waiting for new matched audio";
        return statusText (state, reason, stalled);
    }
    if (available && state == KIRIN_COMPARISON_STATE_ACTIVE && reason == KIRIN_COMPARISON_REASON_NONE)
        return "Live comparison: matching passage";
    if (reason == KIRIN_COMPARISON_REASON_JOIN_STALLED)
        return "No common time: check PRE and POST receive the same passage through this path";
    if (reason == KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT)
        return "Waiting for a passage measured by both";
    if (reason == KIRIN_COMPARISON_REASON_NO_PAIR)
        return "To compare, add PRE before processing and choose it.";
    return reason == KIRIN_COMPARISON_REASON_NONE ? juce::String ("No current matched data: play audio through PRE and POST")
                                                   : statusText (state, reason);
}

// Spectrum owns its own current-data freshness. LEVEL freshness must not hide its
// matched delta legend or MARK; only a pair-level rejection overrides the spectrum.
inline juce::String spectrumStatusText (uint8_t state, uint8_t reason)
{
    switch (reason)
    {
        case KIRIN_COMPARISON_REASON_NO_PAIR:
        case KIRIN_COMPARISON_REASON_PRE_BYPASSED:
        case host_availability::postBypassedReason:
        case KIRIN_COMPARISON_REASON_PRE_INACTIVE:
        case KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH:
        case KIRIN_COMPARISON_REASON_LAYOUT_UNKNOWN:
        case KIRIN_COMPARISON_REASON_AUDITION_ACTIVE:
        case KIRIN_COMPARISON_REASON_UNSUPPORTED_VIEW:
        case KIRIN_COMPARISON_REASON_UNSUPPORTED_METRIC:
            return statusText (state, reason);
        default:
            return {};
    }
}

inline bool notifiesExplicitAction (uint8_t state, uint8_t reason) noexcept
{
    if (state != KIRIN_COMPARISON_STATE_REJECTED
        && state != KIRIN_COMPARISON_STATE_POST_ABSOLUTE)
        return false;
    return reason != KIRIN_COMPARISON_REASON_NONE
        && reason != KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT
        && reason != KIRIN_COMPARISON_REASON_STALE
        && reason != host_availability::postBypassedReason
        && reason != KIRIN_COMPARISON_REASON_LOCAL_INACTIVE;
}
}
