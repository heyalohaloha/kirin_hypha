#include "HostBuffer.h"
#include "ProductSignalApi.h"
#include "../live_compare/ReaperPdcAdapter.h"
#include "../live_compare/CallbackWallClock.h"
#if JUCE_MAC
 #include <CoreAudio/CoreAudio.h>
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
// Observe only an in-process CoreAudio output. A separate hosting service,
// an ambiguous device set or a changing device cannot prove the buffer.
BufferEvidence coreAudioDevice (const HostEvidence& h, BufferSource source)
{
    const auto pid = getpid();
    AudioObjectID process {}, device {}, check {};
    UInt32 running {}, alive {}, frames {}, verify {};
    Float64 rate {};
    if (! property (kAudioObjectSystemObject, kAudioHardwarePropertyTranslatePIDToProcessObject,
                     process, kAudioObjectPropertyScopeGlobal, sizeof (pid), &pid)
        || process == kAudioObjectUnknown
        || ! property (process, kAudioProcessPropertyIsRunningOutput, running) || running != 1
        || ! property (process, kAudioProcessPropertyDevices, device, kAudioObjectPropertyScopeOutput)
        || device == kAudioObjectUnknown
        || ! property (device, kAudioDevicePropertyDeviceIsAlive, alive) || alive != 1
        || ! property (device, kAudioDevicePropertyBufferFrameSize, frames) || ! frames
        || ! property (device, kAudioDevicePropertyNominalSampleRate, rate) || rate != h.rate
        || ! property (device, kAudioDevicePropertyBufferFrameSize, verify) || frames != verify
        || ! property (process, kAudioProcessPropertyDevices, check, kAudioObjectPropertyScopeOutput)
        || check != device) return {};
    const auto now = live_compare::callbackWallNanos();
    return { frames, (Word (process) << 32) | device, h.prepare, now,
             source, now != 0 && h.prepare != 0 };
}
}
#endif

MacDeviceBufferCandidate readMacDeviceBufferCandidate (const HostEvidence& host)
{
   #if JUCE_MAC && defined (__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140200
    if ((host.wrapper == 1 || host.wrapper == 2) && host.prepare && complete (host.executable))
    {
        const auto name = juce::String::fromUTF8 (host.executable);
        if (name == "Studio Pro" || name == "Live")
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
    return name == "Studio Pro" || name == "Studio One" || name == "Sonar" || name == "Cakewalk";
   #else
    juce::ignoreUnused (host);
    return false;
   #endif
}

bool isCubaseStoppedRenderHost (const HostEvidence& host) noexcept
{
   #if JUCE_WINDOWS
    if (host.wrapper != 2 || ! complete (host.executable)) return false;
    auto name = juce::String::fromUTF8 (host.executable);
    if (name.endsWithIgnoreCase (".exe")) name = name.dropLastCharacters (4);
    // Steinberg uses versioned executable names; no arbitrary suffix or
    // path match is accepted (for example, a scanner is not a host).
    const auto suffix = name.substring (6);
    return name.equalsIgnoreCase ("Cubase")
        || (name.startsWithIgnoreCase ("Cubase") && suffix.isNotEmpty()
            && suffix.containsOnly ("0123456789.") && suffix.containsAnyOf ("0123456789"));
   #else
    juce::ignoreUnused (host);
    return false;
   #endif
}

BufferEvidence readHostBuffer (const HostEvidence& h, live_compare::ReaperPdcAdapter& api)
{
    // Never substitute a native callback size, the wrapper's maximum,
    // or a nominal value from a qualification row for a live device fact.
    const auto name = juce::String::fromUTF8 (h.executable);
   #if JUCE_MAC && defined (__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140200
    if (h.wrapper == 1 && (name == "Logic Pro" || name == "Logic Pro X"))
        if (__builtin_available (macOS 14.2, *)) return coreAudioDevice (h, BufferSource::logicDevice);
    // Native Pro Tools can expose its own single HAL output. AAX family
    // admission and a same-version playback-engine check remain separate.
    if (h.wrapper == 3 && name == "Pro Tools")
        if (__builtin_available (macOS 14.2, *)) return coreAudioDevice (h, BufferSource::playbackEngine);
   #endif
    if (h.wrapper == 2 && (name.equalsIgnoreCase ("REAPER") || name.equalsIgnoreCase ("REAPER.exe")))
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
