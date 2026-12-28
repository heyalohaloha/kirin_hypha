#pragma once

#include "../HyphaLanguage.h"
#include <juce_core/juce_core.h>
#include <cstdio>
#if JUCE_MAC
 #include <sys/sysctl.h>
#endif

namespace hypha::app_compare
{
// APP needs a newer OS than the plug-in itself (macOS 12, Windows 10): macOS
// process taps start at 14.2, Windows process loopback at Build 20348, which
// no Windows 10 client reaches (JUCE names Windows 11 from Build 22000, so a
// Server 2022 host counts as older). Only the failure text uses this; the
// capture attempt stays the proof, so an older OS never blocks a capture.
// Darwin 23.2 is macOS 14.2. A release that cannot be read is not an old OS.
inline bool darwinReleaseHasProcessTaps (const char* release) noexcept
{
    int major = 0, minor = 0;
    if (release == nullptr || std::sscanf (release, "%d.%d", &major, &minor) < 1) return true;
    return major > 23 || (major == 23 && minor >= 2);
}

inline bool appCaptureOsSupported() noexcept
{
   #if JUCE_MAC
    // Not __builtin_available: it answers for the host's SDK, and a host linked
    // against SDK 10.15 or older (REAPER: 10.12) is shown macOS 10.16 even on
    // macOS 15, as kern.osproductversion is. The kernel release stays real.
    char release[32] {};
    auto size = sizeof (release);
    if (sysctlbyname ("kern.osrelease", release, &size, nullptr, 0) != 0) return true;
    return darwinReleaseHasProcessTaps (release);
   #elif JUCE_WINDOWS
    return juce::SystemStats::getOperatingSystemType() >= juce::SystemStats::Windows11;
   #else
    return true;
   #endif
}

// Says why APP cannot get audio on this computer. The plug-in's own minimum OS
// is lower, so "Cannot get audio from the app." alone looks like a fault.
inline juce::String appCaptureOsReason()
{
   #if JUCE_WINDOWS
    return hypha::i18n::tr ("APP needs Windows 11.");
   #else
    return hypha::i18n::tr ("APP needs macOS 14.2 or later.");
   #endif
}
} // namespace hypha::app_compare
