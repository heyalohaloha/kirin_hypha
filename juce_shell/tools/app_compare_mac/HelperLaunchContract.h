#pragma once

#include <cstring>
#include <limits>

namespace hypha::app_compare::mac
{
// This launch mode can only admit the launcher-owned QA source with a private
// tap that suppresses its direct playback while tapped. No silent fallback
// to unmuted capture is offered when the isolation argument is missing.
struct QaLaunch
{
    int receiverFd = -1, sourcePid = -1;
    constexpr explicit operator bool() const noexcept { return receiverFd >= 3 && sourcePid > 1; }
};

inline int positiveNumber (const char* text) noexcept
{
    if (!text || !*text) return -1;
    int value = 0;
    for (; *text; ++text)
    {
        if (*text < '0' || *text > '9') return -1;
        const auto digit = *text - '0';
        if (value > (std::numeric_limits<int>::max() - digit) / 10) return -1;
        value = value * 10 + digit;
    }
    return value > 0 ? value : -1;
}

inline QaLaunch parseQaLaunch (int argc, const char* const* argv) noexcept
{
    if (argc != 6 || !argv || !argv[1] || !argv[3] || !argv[5]
        || std::strcmp(argv[1], "--receiver-fd") != 0
        || std::strcmp(argv[3], "--source-pid") != 0
        || std::strcmp(argv[5], "--isolate-qa-source") != 0)
        return {};
    return {positiveNumber(argv[2]), positiveNumber(argv[4])};
}
}
