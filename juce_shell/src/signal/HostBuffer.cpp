#include "HostBuffer.h"
#include "ProductSignalApi.h"
#include "ProductBlockMessage.h"
#include "../live_compare/ReaperPdcAdapter.h"
#include "../live_compare/CallbackWallClock.h"
#if JUCE_MAC
 #include <CoreAudio/CoreAudio.h>
 #include <CoreFoundation/CoreFoundation.h>
 #include <array>
 #include <unistd.h>
#endif

namespace hypha::signal_product
{
#if JUCE_MAC && defined (__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140200
namespace
{
template <typename T>
bool property (AudioObjectID object, AudioObjectPropertySelector selector, T& out,
               AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal,
               UInt32 qualifierSize = 0, const void* qualifier = nullptr)
{
    const AudioObjectPropertyAddress address { selector, scope, kAudioObjectPropertyElementMain };
    UInt32 bytes = 0;
    return AudioObjectGetPropertyDataSize (object, &address, qualifierSize, qualifier, &bytes) == noErr
        && bytes == sizeof (out)
        && AudioObjectGetPropertyData (object, &address, qualifierSize, qualifier, &bytes, &out) == noErr
        && bytes == sizeof (out);
}
// Use the system's current HAL clients, rather than a parent PID, default output or scan cache.
AudioObjectID uniqueRunningLogicOutput()
{
    const AudioObjectPropertyAddress list { kAudioHardwarePropertyProcessObjectList,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    std::array<AudioObjectID, 1024> ids {};
    UInt32 bytes = 0;
    if (AudioObjectGetPropertyDataSize (kAudioObjectSystemObject, &list, 0, nullptr, &bytes) != noErr
        || bytes == 0 || bytes > sizeof (ids) || bytes % sizeof (AudioObjectID) != 0) return {};
    const auto expected = bytes;
    if (AudioObjectGetPropertyData (kAudioObjectSystemObject, &list, 0, nullptr, &bytes, ids.data()) != noErr
        || bytes != expected) return {};
    AudioObjectID selected {};
    for (size_t i = 0; i < bytes / sizeof (AudioObjectID); ++i)
    {
        CFStringRef id = nullptr;
        const auto ok = property (ids[i], kAudioProcessPropertyBundleID, id);
        // CoreAudio returns an owned CFString.
        const auto isLogic = ok && id && CFGetTypeID (id) == CFStringGetTypeID()
                          && CFEqual (id, CFSTR ("com.apple.logic10"));
        if (id != nullptr) CFRelease (id);
        if (! ok) return {}; // cannot prove uniqueness through an unreadable client
        if (! isLogic) continue;
        UInt32 running {};
        if (! property (ids[i], kAudioProcessPropertyIsRunningOutput, running) || running > 1) return {};
        if (running == 0) continue;
        if (selected != kAudioObjectUnknown) return {}; // not an arbitrary first match
        selected = ids[i];
    }
    return selected;
}

// A separate Logic AU uses the independently observed Logic output for buffer geometry only.
BufferEvidence coreAudioDevice (const HostEvidence& h, BufferSource source, bool separateLogicAu = false)
{
    const auto pid = getpid();
    AudioObjectID process = separateLogicAu ? uniqueRunningLogicOutput() : kAudioObjectUnknown;
    AudioObjectID device {}, check {};
    UInt32 running {}, runningAgain {}, alive {}, frames {}, verify {};
    Float64 rate {}, rateAgain {};
    if ((! separateLogicAu && ! property (kAudioObjectSystemObject, kAudioHardwarePropertyTranslatePIDToProcessObject,
                                           process, kAudioObjectPropertyScopeGlobal, sizeof (pid), &pid))
        || process == kAudioObjectUnknown
        || ! property (process, kAudioProcessPropertyIsRunningOutput, running) || running != 1
        || ! property (process, kAudioProcessPropertyDevices, device, kAudioObjectPropertyScopeOutput)
        || device == kAudioObjectUnknown
        || ! property (device, kAudioDevicePropertyDeviceIsAlive, alive) || alive != 1
        || ! property (device, kAudioDevicePropertyBufferFrameSize, frames) || ! frames || frames > 4096
        || ! property (device, kAudioDevicePropertyNominalSampleRate, rate) || rate != h.rate
        || ! property (device, kAudioDevicePropertyBufferFrameSize, verify) || frames != verify
        || ! property (process, kAudioProcessPropertyDevices, check, kAudioObjectPropertyScopeOutput)
        || check != device
        || ! property (device, kAudioDevicePropertyNominalSampleRate, rateAgain)
        || ! matchingNominalRates (h.rate, rate, rateAgain)
        || ! property (process, kAudioProcessPropertyIsRunningOutput, runningAgain) || runningAgain != 1
        || (separateLogicAu && uniqueRunningLogicOutput() != process)) return {};
    const auto now = live_compare::callbackWallNanos();
    return { frames, (Word (process) << 32) | device, h.prepare, now,
             source, now != 0 && h.prepare != 0 };
}
}
#endif

MacDeviceBufferCandidate readMacDeviceBufferCandidate (const HostEvidence& host)
{
   #if JUCE_MAC && defined (__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140200
    if ((host.wrapper == 1 || host.wrapper == 2 || host.wrapper == 3)
        && host.prepare && complete (host.executable))
    {
        const auto name = juce::String::fromUTF8 (host.executable);
        // Named local clients only. Use the same complete Cubase basename/
        // numeric-major check as a displayed reason, never the default device.
        // The result stays HAL-only; it cannot fill h.buffer or start audio.
        if (macLocalDeviceProbeLabel (host.wrapper, name))
        {
            if (__builtin_available (macOS 14.2, *))
            {
                const auto observed = coreAudioDevice (host, BufferSource::unknown);
                if (observed.valid && observed.frames <= 4096)
                    return { observed.frames, observed.deviceIdentity, observed.generation, observed.observedAtNs };
            }
        }
    }
   #else
    juce::ignoreUnused (host);
   #endif
    return {};
}

bool isWindowsVst3WithoutDeviceBufferReadback (const HostEvidence& host) noexcept
{
   #if JUCE_WINDOWS
    if (host.wrapper != 2 || ! complete (host.executable)) return false;
    const auto name = juce::String::fromUTF8 (host.executable);
    return studioDeviceBufferNotice (host.wrapper, host.executable) || windowsSonarDeviceBufferNotice (host.wrapper, name);
   #else
    juce::ignoreUnused (host);
    return false;
   #endif
}

bool isWindowsProToolsAaxWithoutDeviceBufferReadback (const HostEvidence& host) noexcept
{
   #if JUCE_WINDOWS
    if (host.wrapper != 3 || ! complete (host.executable) || ! complete (host.version)) return false;
    return proToolsAaxHostLabel (host.wrapper, juce::String::fromUTF8 (host.executable));
   #else
    juce::ignoreUnused (host);
    return false;
   #endif
}

bool isCubaseStoppedRenderHost (const HostEvidence& host) noexcept
{
   #if JUCE_WINDOWS
    if (host.wrapper != 2 || ! complete (host.executable)) return false;
    // Select only the passive per-side probe. It never authorizes a signal or a joined pair.
    return cubaseVst3DeviceBufferNotice (host.wrapper, host.executable);
   #else
    juce::ignoreUnused (host);
    return false;
   #endif
}

BufferEvidence readHostBuffer (const HostEvidence& h, live_compare::ReaperPdcAdapter& api, bool separateLogicAu)
{
    // Never substitute a native callback size, the wrapper's maximum,
    // or a nominal value from a qualification row for a live device fact.
    const auto name = juce::String::fromUTF8 (h.executable);
   #if JUCE_MAC && defined (__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140200
    if (h.wrapper == 1 && (name == "Logic Pro" || name == "Logic Pro X"))
        if (__builtin_available (macOS 14.2, *)) return coreAudioDevice (h, BufferSource::logicDevice, separateLogicAu);
    // Native Pro Tools can expose its own single HAL output. AAX family
    // admission and a same-version playback-engine check remain separate.
    if (h.wrapper == 3 && name == "Pro Tools")
        if (__builtin_available (macOS 14.2, *)) return coreAudioDevice (h, BufferSource::playbackEngine);
   #endif
    if (separateLogicAu) return {}; // no fallback to a different DAW, process or API
    // A basename permits asking the real extension, not trusting it as device
    // data: readStoppedDevice still requires a verified host API and fresh readings.
    if (reaperVst3DisplayName (h.wrapper, name))
    {
        BufferEvidence evidence {};
        if (api.readStoppedDevice (h.rate, evidence.frames, evidence.deviceIdentity,
                                   evidence.route, evidence.topology))
        {
            evidence.generation = h.prepare;
            evidence.observedAtNs = live_compare::callbackWallNanos();
            evidence.source = BufferSource::reaper;
            evidence.valid = evidence.observedAtNs && evidence.generation && evidence.deviceIdentity;
        }
        return evidence;
    }
    return {};
}
}
