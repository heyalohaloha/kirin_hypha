#pragma once

#include "kirin_hypha_ffi.h"
#include <limits>
#include "HyphaSessionPresentation.h"

namespace hypha::observatory
{
// Rust's standalone poll writes availability as 0/1 in a complete frame.
// In a busy comparison poll it updates local facts but does not touch availability.
// Keep the marker within this caller; never present a non-boolean ABI flag.
template <typename Poll>
bool pollLiveDeltaFrame (KirinObservatoryFrame& frame, Poll&& poll)
{
    constexpr auto comparisonUnwritten = std::numeric_limits<uint8_t>::max();
    const auto prior = frame;
    frame.delta_available = comparisonUnwritten;
    if (! poll (frame))
    {
        frame = prior;
        return false;
    }
    if (frame.delta_available != comparisonUnwritten)
        return true; // Fresh comparison, possibly only a 400 ms window; do not gate on ΔS.

    const auto& oldMeter = prior.meter;
    const auto& newMeter = frame.meter;
    // A stopped observation clock invalidates a retained comparison even
    // before the host changes the meter generation or signal state.
    const bool sameRun = prior.version == frame.version
        && !prior.meter_stalled && !frame.meter_stalled
        && prior.signal_state == KIRIN_SIGNAL_STATE_ACTIVE
        && frame.signal_state == KIRIN_SIGNAL_STATE_ACTIVE
        && oldMeter.state == KIRIN_METER_SESSION_ACTIVE
        && newMeter.state == KIRIN_METER_SESSION_ACTIVE
        && session_presentation::sameIdentity (oldMeter, newMeter)
        && prior.comparison_identity == frame.comparison_identity
        && prior.comparison_generation == frame.comparison_generation
        && oldMeter.observed_frames <= newMeter.observed_frames
        && oldMeter.active_frames <= newMeter.active_frames;
    frame.delta_available = sameRun ? prior.delta_available : 0u;
    if (! sameRun)
    {
        // The new local meter must not attach the previous run's TP/CREST (or expose any
        // previous LEVEL delta through availability). A fresh W5 packet is still eligible.
        frame.delta.true_peak = frame.delta.crest = std::numeric_limits<double>::quiet_NaN();
        if (prior.delta_available != 0u && frame.signal_state == KIRIN_SIGNAL_STATE_ACTIVE
            && newMeter.state == KIRIN_METER_SESSION_ACTIVE)
        {
            frame.comparison_state = KIRIN_COMPARISON_STATE_PREPARING;
            frame.comparison_reason = KIRIN_COMPARISON_REASON_AWAITING_MEASUREMENT;
        }
    }
    return true;
}
}
