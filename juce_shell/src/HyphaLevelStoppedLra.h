#pragma once
#include "kirin_hypha_ffi.h"
#include <cmath>
#include <cstdint>

namespace hypha::observatory::stopped_lra
{
// Presentation only: a stopped finite observation is useful even when the live
// meter would still say WARMING. This does not certify the final input tail.
inline std::uint8_t shownState (const KirinObservatoryFrame& frame,
                                const KirinMeterSession& shown) noexcept
{
    if (frame.lra_state == KIRIN_LRA_WARMING
        && frame.signal_state == KIRIN_SIGNAL_STATE_INACTIVE
        && frame.meter.state == KIRIN_METER_SESSION_PAUSED
        && frame.meter.active_frames != 0
        && shown.generation == frame.meter.generation
        && shown.measurement_epoch == frame.meter.measurement_epoch
        && shown.sample_rate == frame.meter.sample_rate && shown.channels == frame.meter.channels
        && shown.observed_frames == frame.meter.observed_frames
        && shown.active_frames == frame.meter.active_frames
        && std::isfinite (shown.lra))
        return KIRIN_LRA_READY;
    return frame.lra_state;
}
// What the LRA place says until there is a value: the seconds still needed while audio plays,
// and after a stop that the 60 seconds were not reached. Short, so the number is never cut.
inline bool stoppedShort (const KirinObservatoryFrame& frame) noexcept
{
    return frame.signal_state == KIRIN_SIGNAL_STATE_INACTIVE && frame.meter.state == KIRIN_METER_SESSION_PAUSED;
}
inline int secondsToGo (const KirinObservatoryFrame& frame) noexcept
{
    const auto elapsed = static_cast<int> (std::floor (frame.lra_elapsed_seconds));
    return elapsed < 0 ? 60 : elapsed >= 59 ? 1 : 60 - elapsed;
}
// A stopped I with pending unproved input is also a processed-prefix value.
inline bool integratedProcessedOnly (const KirinObservatoryFrame& frame,
                                     const KirinMeterSession& shown,
                                     bool summaryPending, bool stoppedLoudnessComplete) noexcept
{
    return summaryPending && ! stoppedLoudnessComplete
        && frame.signal_state == KIRIN_SIGNAL_STATE_INACTIVE
        && frame.meter.state == KIRIN_METER_SESSION_PAUSED
        && frame.meter.active_frames != 0 && std::isfinite (shown.lufs_i)
        && shown.generation == frame.meter.generation
        && shown.measurement_epoch == frame.meter.measurement_epoch
        && shown.sample_rate == frame.meter.sample_rate && shown.channels == frame.meter.channels
        && shown.active_frames == frame.meter.active_frames
        && shown.observed_frames == frame.meter.observed_frames;
}
// A usable stopped readout is not a final whole-pass LRA without exact input coverage.
inline bool processedOnly (const KirinObservatoryFrame& frame,
                           const KirinMeterSession& shown, bool complete) noexcept
{
    return !complete && frame.signal_state == KIRIN_SIGNAL_STATE_INACTIVE
        && frame.meter.state == KIRIN_METER_SESSION_PAUSED
        && shownState (frame, shown) == KIRIN_LRA_READY && std::isfinite (shown.lra)
        && frame.meter.active_frames != 0
        && shown.generation == frame.meter.generation
        && shown.measurement_epoch == frame.meter.measurement_epoch
        && shown.sample_rate == frame.meter.sample_rate && shown.channels == frame.meter.channels
        && shown.observed_frames == frame.meter.observed_frames
        && shown.active_frames == frame.meter.active_frames;
}
}
