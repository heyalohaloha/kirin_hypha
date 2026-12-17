#pragma once

#include "../HyphaLanguage.h"
#include <juce_core/juce_core.h>

namespace hypha::app_compare
{
// APP needs a newer OS than the plug-in itself (macOS 12, Windows 10): macOS
// process taps start at 14.2, Windows process loopback at Build 20348, which
// no Windows 10 client reaches (JUCE names Windows 11 from Build 22000, so a
// Server 2022 host counts as older). Only the failure text uses this; the
// capture attempt stays the proof, so an older OS never blocks a capture.
inline bool appCaptureOsSupported() noexcept
{
   #if JUCE_MAC
    if (__builtin_available (macOS 14.2, *)) return true;
    return false;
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
