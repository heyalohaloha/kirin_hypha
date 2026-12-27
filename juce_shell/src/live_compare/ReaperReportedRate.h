#pragma once
#include <string_view>
namespace hypha::live_compare {
// GetAudioDeviceInfo SRATE is trusted only when its ENTIRE decimal is the
// prepared integral rate. No whitespace, exponent, trailing dot or suffix.
inline constexpr bool reaperRateEquals (std::string_view s, unsigned expected) noexcept
{
    if (! expected || s.empty()) return false;
    unsigned value = 0;
    bool dot = false, digit = false, fraction = false;
    for (auto c : s) {
        if (c == '.' && ! dot && digit) { dot = true; continue; }
        if (c < '0' || c > '9') return false;
        const auto n = unsigned (c - '0');
        if (dot) { if (n != 0) return false; fraction = true; }
        else {
            if (n > expected || value > (expected - n) / 10u) return false;
            value = value * 10u + n; digit = true;
        }
    }
    return digit && (! dot || fraction) && value == expected;
}
// GetAudioDeviceInfo MODE names the driver type (WASAPI, ASIO). macOS has only
// CoreAudio: REAPER answers true with an empty MODE there. That is an answer,
// not a failed read. The output device itself must always have a name.
inline constexpr bool reaperDeviceNamed (bool modeAnswered, std::string_view mode,
                                         std::string_view output, bool windows) noexcept
{ return modeAnswered && ! output.empty() && (! windows || ! mode.empty()); }
}
