#pragma once
#include <string_view>

namespace hypha::measure_face
{
// A message about the current passive read, never an output release authorization.
enum class ReleaseObservation { other, offline, noRecentProcessing, formatChanging, measuring };
constexpr const char* releaseHint (ReleaseObservation observation) noexcept
{
    switch (observation)
    {
        case ReleaseObservation::offline: return "Output has not returned. End or dismiss the DAW export, keep the original measurement pair stopped, then wait for quiet.";
        case ReleaseObservation::noRecentProcessing: return "No recent DAW audio processing. If an export window is open, finish or dismiss it. Check the original device and track, and keep playback stopped.";
        case ReleaseObservation::formatChanging: return "Audio processing changed. Restore the original device, sample rate and buffer. Keep playback stopped; wait for quiet. Output return is not confirmed.";
        case ReleaseObservation::measuring: return "Output cannot be restored while measuring. Press Stop first, then follow the mute notice.";
        default: return "Output return not confirmed. Stop playback, recording or render; wait for quiet and retry.";
    }
}
// Whether a hint says why this very press was refused.
constexpr bool namesReleaseReason (std::string_view hint) noexcept { return hint != releaseHint (ReleaseObservation::other); }
}
