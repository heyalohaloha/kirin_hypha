#pragma once
#include "kirin_hypha_ffi.h"
#include "kirin_hypha_measure_display_ffi.h"
#include <cmath>

namespace hypha::measure_face
{
// The ordinary POST meter and a proven TIME pair are different observations.
// Never substitute the newer local meter for the POST side of a pair.
struct Live
{
    bool local = false;
    bool paired = false;
    const char* hint = "";
};

inline Live live (const KirinObservatoryFrame* frame, bool isolated, int pairStatus,
                  unsigned soundState, const KirinMeasureSoundView& sound, bool playing = false,
                  bool localFresh = true, bool unverifiedAuCycle = false, bool parameterBypassed = false)
{
    if (isolated) return { false, false, "End A/B and play the song" };
    if (parameterBypassed) return { false, false, "Turn off bypass on POST" };
    if (frame == nullptr || frame->version != KIRIN_OBSERVATORY_FRAME_VERSION)
        return { false, false, "Waiting for POST. Check playback" };
    if (frame->signal_state == KIRIN_SIGNAL_STATE_BYPASSED)
        return { false, false, "Turn off bypass on POST" };
    if (frame->comparison_reason == KIRIN_COMPARISON_REASON_AUDITION_ACTIVE)
        return { false, false, "End the audition and play the song" };
    const auto& meter = frame->meter;
    if (frame->meter_stalled) return { false, false, "Check playback and turn POST on" };
    if (frame->signal_state != KIRIN_SIGNAL_STATE_ACTIVE || meter.state != KIRIN_METER_SESSION_ACTIVE)
        return { false, false, playing ? "Play a passage with sound" : "Start DAW playback." };
    const auto local = localFresh && meter.observed_frames != 0 && std::isfinite (meter.lufs_m);
    if (meter.channels != 2 || frame->comparison_reason == KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH)
        return { local, false, "Use stereo PRE and POST to compare" };
    if (soundState == KIRIN_MEASURE_SOUND_NO_PAIR || pairStatus == KIRIN_PAIR_STATUS_UNPAIRED)
        return { local, false, "POST can measure alone. To compare, choose PRE above; if none is listed, add PRE before POST." };
    if (pairStatus != KIRIN_PAIR_STATUS_PAIRED)
        return { local, false, "Waiting for PRE. Play its track or reselect PRE." };
    // A stopped or bypassed PRE wins over the last READY pair (Astra 12-13 A-5).
    if (frame->comparison_reason == KIRIN_COMPARISON_REASON_PRE_BYPASSED)
        return { local, false, "Turn off bypass on PRE" };
    if (frame->comparison_reason == KIRIN_COMPARISON_REASON_PRE_INACTIVE)
        return { local, false, "Play audio through PRE" };
    if (soundState == KIRIN_MEASURE_SOUND_READY && sound.count > 0
        && sound.count <= KIRIN_MEASURE_SOUND_POINTS)
    {
        const auto& point = sound.points[sound.count - 1];
        if (std::isfinite (point.pre_lufs_m) && std::isfinite (point.post_lufs_m)
            && std::isfinite (point.delta_lu)
            && point.post_lufs_m - point.pre_lufs_m == point.delta_lu)
            return { local, true, "" };
    }
    if (soundState == KIRIN_MEASURE_SOUND_READY)
        return { local, false, "Incomplete paired reading. Replay the same 400 ms through PRE and POST." };
    if (unverifiedAuCycle && soundState == KIRIN_MEASURE_SOUND_NO_ALIGNED_LOUDNESS)
        return { local, false, "SOUND needs 0.4 s of matching audio. Try one pass without Cycle" };
    if (frame->comparison_reason == KIRIN_COMPARISON_REASON_JOIN_STALLED)
        return { local, false, "SOUND: no common 400 ms. Check PRE and POST on the same signal path." };
    if (playing && soundState == KIRIN_MEASURE_SOUND_NO_ALIGNED_LOUDNESS)
        return { local, false, "Waiting for the same 400 ms through PRE and POST." };
    if (soundState == KIRIN_MEASURE_SOUND_UNAVAILABLE)
        return { local, false, "Check PRE playback and end any audition" };
    return { local, false, "Play through PRE and POST together" };
}
}
