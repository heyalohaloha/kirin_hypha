#pragma once
#include <cmath>

namespace hypha::display_decimal
{
// Presentation only: agree with the established LU/TIME/REFERENCE half-away
// policy. Never round the stored measurement, gain or comparison decision.
inline double rounded (double value, int places) noexcept
{
    if (!std::isfinite (value) || places < 0 || places > 6) return value;
    const auto scale = std::pow (10.0, places);
    const auto magnitude = std::abs (value);
    const auto scaled = magnitude * scale;
    if (!std::isfinite (scaled) || scaled >= 0x1p52) return value;
    const auto base = std::floor (scaled);
    // Multiplication can land a nominal decimal half a binary ULP below it
    // (39.995 * 100). Compare against the correctly represented threshold
    // in the input's own scale. Adjacent representable input values stay
    // on their own sides; no arbitrary epsilon moves a true below-half up.
    const auto threshold = (base + 0.5) / scale;
    const auto result = (base + (magnitude >= threshold ? 1.0 : 0.0)) / scale;
    // A value that rounds to zero is shown without a sign: never "-0.0".
    return result == 0.0 ? 0.0 : std::copysign (result, value);
}

// Float observations use their own representable half boundary. Do not round stored values.
inline double roundedFloat (float value, int places) noexcept
{
    if (! std::isfinite (value) || places < 0 || places > 6) return value;
    const auto scale = std::pow (10.0, places);
    const auto magnitude = std::abs (static_cast<double> (value));
    const auto scaled = magnitude * scale;
    if (! std::isfinite (scaled) || scaled >= 0x1p23) return value;
    const auto base = std::floor (scaled);
    const auto threshold = static_cast<float> ((base + 0.5) / scale);
    const auto result = (base + (magnitude >= static_cast<double> (threshold) ? 1.0 : 0.0)) / scale;
    return result == 0.0 ? 0.0 : std::copysign (result, value);
}
}
