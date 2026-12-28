#pragma once

#include <juce_core/juce_core.h>
#include <ctime>
#include <iomanip>
#include <locale>
#include <sstream>
#include <tuple>

namespace hypha::evidence_timestamp
{
// Preserve the local wall time and its offset at this instant, including ambiguous
// DST-fold times. Never apply a global locale or format fractional seconds as a float.
inline juce::String localIso8601 (juce::Time instant)
{
    const auto milliseconds = instant.toMilliseconds();
    const auto remainder = milliseconds % 1000;
    const auto whole = milliseconds / 1000 - (remainder < 0 ? 1 : 0);
    const auto second = static_cast<std::time_t> (whole);
    if (static_cast<juce::int64> (second) != whole) return {};
    std::tm local {}, utc {};
#if defined (_WIN32)
    if (::localtime_s (&local, &second) != 0 || ::gmtime_s (&utc, &second) != 0) return {};
#else
    if (::localtime_r (&second, &local) == nullptr || ::gmtime_r (&second, &utc) == nullptr) return {};
#endif
    const auto localDay = std::tie (local.tm_year, local.tm_mon, local.tm_mday);
    const auto utcDay = std::tie (utc.tm_year, utc.tm_mon, utc.tm_mday);
    const auto dayDifference = localDay < utcDay ? -1 : utcDay < localDay ? 1 : 0;
    const auto offset = dayDifference * 86400 + (local.tm_hour - utc.tm_hour) * 3600
        + (local.tm_min - utc.tm_min) * 60 + local.tm_sec - utc.tm_sec;
    if (offset <= -86400 || offset >= 86400 || offset % 60 != 0) return {};
    const auto offsetMinutes = (offset < 0 ? -offset : offset) / 60;
    std::ostringstream s;
    s.imbue (std::locale::classic());
    s << std::setfill ('0') << std::setw (4) << local.tm_year + 1900
      << '-' << std::setw (2) << local.tm_mon + 1 << '-' << std::setw (2) << local.tm_mday
      << 'T' << std::setw (2) << local.tm_hour << ':' << std::setw (2) << local.tm_min
      << ':' << std::setw (2) << local.tm_sec << '.' << std::setw (3) << (remainder < 0 ? remainder + 1000 : remainder);
    if (offset == 0) s << 'Z';
    else s << (offset < 0 ? '-' : '+') << std::setw (2) << offsetMinutes / 60 << ':' << std::setw (2) << offsetMinutes % 60;
    return juce::String (s.str());
}
}
