#pragma once
#include <juce_audio_processors/juce_audio_processors.h> // the DAW list only; nothing to link

namespace hypha::measure_face
{
// The stopped reasons a confirmed device buffer (signal/ConfirmedDeviceBuffer.h) replaces: the DAW's
// plug-in API does not report it, so the measurement waits for the user's choice.
inline bool deviceBufferBlock (const juce::String& code)
{
    for (const auto* one : { "BLOCKED BUFFER", "BLOCKED BUFFER SOURCE", "BLOCKED SONAR DEVICE BUFFER",
                             "BLOCKED STUDIO PRO DEVICE BUFFER", "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY",
                             "BLOCKED CUBASE DEVICE BUFFER", "BLOCKED CUBASE MAC OUTPUT ONLY",
                             "BLOCKED CUBASE GEOMETRY ONLY", "BLOCKED CUBASE STOPPED TIMING",
                             "BLOCKED CUBASE OBSERVATION CHANGED", "BLOCKED AAX PLAYBACK ENGINE" })
        if (code == one) return true;
    return false;
}
inline constexpr const char* chooseDeviceBufferLabel = "Choose device buffer";
// The DAW this process is, for the codes that do not tell it. The editor sets it; so does a test.
inline juce::PluginHostType::HostType& deviceBufferHost()
{
    static auto host = juce::PluginHostType::UnknownHost;
    return host;
}
// The first line names where the DAW shows the value. The code tells the DAW where it can; else the
// host does (Live, Bitwig, Logic, REAPER); a DAW neither tells gets the general line.
inline const char* chooseDeviceBufferReason (const juce::String& code)
{
    if (code.startsWith ("BLOCKED CUBASE "))
        return "Check the buffer value in Cubase's Studio Setup.\nPick the same value with Choose device buffer.";
    if (code == "BLOCKED SONAR DEVICE BUFFER")
        return "Check the buffer value in Sonar/Cakewalk's Driver Settings.\nPick the same value with Choose device buffer.";
    if (code.startsWith ("BLOCKED STUDIO PRO "))
        return "Check Device Buffer Size in Studio Pro's Audio Setup.\nPick the same value with Choose device buffer.";
    if (code == "BLOCKED AAX PLAYBACK ENGINE")
        return "Check H/W Buffer Size in Pro Tools' Playback Engine.\nPick the same value with Choose device buffer.";
    using Host = juce::PluginHostType;
    const auto host = deviceBufferHost();
    if (host >= Host::AbletonLive6 && host <= Host::AbletonLiveGeneric)
        return "Check the buffer value in Live's Audio settings.\nPick the same value with Choose device buffer.";
    if (host == Host::BitwigStudio)
        return "Check Block size in Bitwig Studio's Settings > Audio.\nPick the same value with Choose device buffer.";
    if (host == Host::AppleLogic)
        return "Check I/O Buffer Size in Logic Pro's Audio settings.\nPick the same value with Choose device buffer.";
    if (host == Host::Reaper)
        return "Check the buffer value in REAPER's Preferences > Audio > Device.\nPick the same value with Choose device buffer.";
    return "Check the buffer size in the DAW audio settings.\nPick the same value with Choose device buffer.";
}

// The chooser already names the next operation. Carry the additional condition without
// repeating the setting-check action from MeasureLayout::blockText.
inline const char* chooseDeviceBufferFact (const juce::String& code) noexcept
{
    if (code == "BLOCKED BUFFER SOURCE") return "Device buffer not confirmed.";
    if (code == "BLOCKED SONAR DEVICE BUFFER") return "Sonar/Cakewalk I/O buffer is unverified.";
    if (code == "BLOCKED STUDIO PRO DEVICE BUFFER") return "I/O buffer not verified. Not Dropout Protection.";
    if (code == "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY")
        return "Mac output buffer verified. Studio Pro processing size while stopped is unverified. That setting alone does not confirm the processing size.";
    if (code == "BLOCKED CUBASE DEVICE BUFFER") return "Cubase buffer unverified.";
    if (code == "BLOCKED CUBASE MAC OUTPUT ONLY")
        return "Mac output buffer observed. Cubase processing size and the PRE/POST pair are unverified.";
    if (code == "BLOCKED CUBASE GEOMETRY ONLY") return "Stopped blocks received. A block size is not the device buffer.";
    if (code == "BLOCKED CUBASE STOPPED TIMING") return "Cubase stopped timing is not confirmed. If Audio Mixdown is open, close it.";
    if (code == "BLOCKED CUBASE OBSERVATION CHANGED") return "Cubase stopped timing no longer matches this PRE or POST instance.";
    if (code == "BLOCKED AAX PLAYBACK ENGINE") return "Buffer unconfirmed.";
    return "I/O buffer unconfirmed. The setting alone does not confirm stopped processing.";
}
template<class Translate>
inline juce::String chooseDeviceBufferHelp (const juce::String& code, Translate translate)
{
    const auto safety = code == "BLOCKED AAX PLAYBACK ENGINE"
        ? "Close the window and leave playback stopped." : "Keep playback stopped";
    return translate (chooseDeviceBufferReason (code)) + "\n"
        + translate (chooseDeviceBufferFact (code)) + "\n" + translate (safety);
}
}
