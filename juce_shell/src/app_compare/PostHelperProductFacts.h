#pragma once

#include <cstdint>

#if defined(__APPLE__)
 #include <CoreAudio/CoreAudio.h>
#endif

namespace hypha::app_compare
{
struct NativeFormatFacts { std::uint32_t rateHz = 0, clockDomain = 0, formatGeneration = 0; };

constexpr NativeFormatFacts nativeFormat(double rate) noexcept
{
    if (rate != 44100.0 && rate != 48000.0 && rate != 96000.0)
        return {};
    const auto hz = static_cast<std::uint32_t>(rate);
    return {hz, 1, hz / 100};
}

#if defined(__APPLE__)
// This is a format observation only. The picker owns the explicit choice,
// and the Core Audio tap owns OS permission, including any system prompt.
inline NativeFormatFacts currentNativeFormat() noexcept
{
    AudioObjectPropertyAddress address {kAudioHardwarePropertyDefaultOutputDevice,
                                        kAudioObjectPropertyScopeGlobal,
                                        kAudioObjectPropertyElementMain};
    AudioDeviceID device = kAudioObjectUnknown;
    UInt32 size = sizeof(device);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, &device) != noErr
        || device == kAudioObjectUnknown || size != sizeof(device))
        return {};
    address.mSelector = kAudioDevicePropertyNominalSampleRate;
    Float64 rate = 0.0;
    size = sizeof(rate);
    if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &rate) != noErr
        || size != sizeof(rate))
        return {};
    auto facts = nativeFormat(rate);
    if (facts.rateHz == 0)
        return {};

    // Helper and POST use the same Core Audio object on this machine.
    // Recheck after reading the rate so a switch during the query cannot
    // attach one device's rate to another device's capture.
    address.mSelector = kAudioHardwarePropertyDefaultOutputDevice;
    AudioDeviceID current = kAudioObjectUnknown;
    size = sizeof(current);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, &current) != noErr
        || size != sizeof(current) || current != device)
        return {};
    // Rate is already a separate wire field. Use actual device identity
    // here instead of giving every same-rate device the same generation.
    facts.formatGeneration = static_cast<std::uint32_t>(device);
    return facts;
}
#endif
}
