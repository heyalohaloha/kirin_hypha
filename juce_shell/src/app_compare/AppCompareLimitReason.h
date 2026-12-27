#pragma once

#include <cstdint>
#include <cstring>

namespace hypha::app_compare
{
// Why the App is being held below the matched level, as the screen may say it. A single short peak
// is not a reason: the look-ahead limiter takes it and lets go within 60 ms.
enum class AppLimitReason : std::uint8_t { none, peak, loudness }; // -1 dBTP ceiling, +10 LU guard

// The measured loss of one block, carried in one word so that the three are read together.
struct AppLossFacts
{
    float power = 1.f;  // AppPeakLoss: what the ceiling left of the 3 s energy
    bool valid = false; // the 3 s window is filled: "nothing lost" is not "not known yet"
    AppLimitReason reason = AppLimitReason::none;

    std::uint64_t pack() const noexcept
    {
        std::uint32_t bits {};
        std::memcpy (&bits, &power, sizeof bits);
        return bits | (static_cast<std::uint64_t> (valid) << 32) | (static_cast<std::uint64_t> (reason) << 33);
    }
    static AppLossFacts unpack (std::uint64_t word) noexcept
    {
        AppLossFacts facts;
        const auto bits = static_cast<std::uint32_t> (word);
        std::memcpy (&facts.power, &bits, sizeof bits);
        facts.valid = ((word >> 32) & 1u) != 0;
        facts.reason = static_cast<AppLimitReason> ((word >> 33) & 3u);
        return facts;
    }
};
}
