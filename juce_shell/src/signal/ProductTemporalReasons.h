#pragma once
#include <cmath>
// Existing state fields carry these values only until the saved not_measured
// state is produced. Existing bin reason can carry the exact English sentence.
namespace hypha::signal_product
{
inline constexpr bool validLevelQualifier (unsigned value, bool truePeak) noexcept
{
    return (value & 3u) <= 2u && (value & ~(truePeak ? 7u : 3u)) == 0u;
}
inline constexpr const char* postClipWarningText = "POST hit 0 dBFS. Check the input for clipping.";
inline constexpr const char* temporalReason (unsigned state) noexcept
{
    switch (state)
    {
        case 5: return "The level has not settled.";
        case 6: return "The value moved during the take, so one number would mislead.";
        case 7: return "The take is too short to confirm a settled value.";
        case 8: return "Noise prevents a reliable single value.";
        case 9: return "Noise: the value is within this range.";
        case 1: return "It moved within this range while measured.";
        default: return "";
    }
}

// A level point whose take does not hold its reading windows (gain_windows.rs).
inline constexpr const char* tooShortLevelText = "The sound is too short to measure. Use 1 second or longer.";
// The reason of a level point that is not one number.
inline constexpr const char* levelReason (unsigned state) noexcept
{
    return state == 7u ? tooShortLevelText : temporalReason (state);
}

// Kind 48 only. Existing 0–9 codes and all measured-value displays stay unchanged.
inline constexpr const char* unreadChannelReason (double number, double mask) noexcept
{
    if(number==10.) {
        if(mask==1.) return "No signal on L";
        if(mask==2.) return "No signal on R";
        if(mask==3.) return "No signal";
    }
    return "NOT MEASURED";
}

inline constexpr const char* distortionNoiseRangeReason() noexcept { return "Noise: the value while recording is within this range."; }

// levels[2][4] of a level point (measure_product_level_gain.rs): 0 measured,
// 1 varying, 2 not measured, 3 below floor, 4 out of range, 5 still settling
// (a range only), 7 too short to read, 8 noise (no number), 9 noise (range only).
inline constexpr bool knownLevelState (double state) noexcept
{
    return state == 0. || state == 1. || state == 2. || state == 3. || state == 4.
        || state == 5. || state == 7. || state == 8. || state == 9.;
}

inline bool validLevelState(double state, double low, double high) noexcept
{
    return knownLevelState(state) && (state != 9. || (std::isfinite(low) && std::isfinite(high)
        && high > low && high-low <= 1.));
}

// The words of a level point that has no number.
inline constexpr const char* levelStateText (double state) noexcept
{
    return state == 3. ? "BELOW FLOOR" : state == 4. ? "OUT OF RANGE"
        : state == 7. ? levelReason (7u)
        : state == 8. ? temporalReason (8u) : state == 9. ? temporalReason (9u) : "NOT MEASURED";
}
}
