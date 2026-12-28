#pragma once
#include "../HostExecutableIdentity.h"
#include "MeasureAdmissionFeedback.h"
#include "PassiveObservation.h"
#include "ReaperStoppedHostAlias.h"
#include <juce_core/juce_core.h>
#include <cstring>
#include <string_view>

namespace hypha::signal_product
{
constexpr bool signalMenuSelectionExpired (juce::uint64 offeredRevision, juce::uint64 currentRevision) noexcept
{
    return offeredRevision != currentRevision;
}

constexpr bool displayCompletedSignalWhilePlayback (unsigned mode, bool hasTerminal, bool settling,
                                                    std::string_view nextReason) noexcept
{
    // A read-only terminal observation is not the next start offer. Playback
    // alone does not change an already observed number. Tail and identity /
    // format changes still take the existing path.
    return mode == 2 && hasTerminal && !settling
        && (nextReason == "BLOCKED PLAYING" || nextReason == "BLOCKED AU LOGIC PLAYING");
}

inline bool logicAuName (const juce::String& name) noexcept
{
    return name == "Logic Pro" || name == "Logic Pro X";
}

inline bool auHelperName (const juce::String& name) noexcept
{
    return host_identity::audioUnitHelper (name);
}

// The raw AU property version is an opaque observation, not an app-bundle build.
constexpr juce::uint32 logicAuReportVersion (juce::uint64 packed) noexcept
{
    const auto kind = packed >> 32; // includes the sticky changed bit; never mask it out
    return kind == 1 || kind == 2 ? static_cast<juce::uint32> (packed) : 0;
}

// Control-thread diagnostic only. No local geometry or label is a start grant.
constexpr const char* cubaseObservationBlock (bool observed, bool identity, bool staged) noexcept
{
    return ! observed ? "BLOCKED CUBASE STOPPED TIMING" : ! identity ? "BLOCKED IDENTITY"
        : ! staged ? "BLOCKED CUBASE OBSERVATION CHANGED" : "BLOCKED CUBASE GEOMETRY ONLY";
}

inline constexpr auto aaxStoppedTransportBlock = "BLOCKED AAX TRANSPORT UNCONFIRMED";
inline constexpr auto logicStoppedRouteBlock = "BLOCKED AU LOGIC STOPPED CALLBACK";
inline constexpr auto logicNonQuietBlock = "BLOCKED LOGIC PRE CHECK NOT QUIET";
inline bool attributedLogicAu (const juce::String& executable, juce::uint64 report) noexcept
{
    return logicAuName (executable) || (auHelperName (executable) && logicAuReportVersion (report) != 0);
}
// A positive observation can explain why an offer is unavailable. Prior
// positives retained in Status do not replace a fresh, quiet ready offer.
inline constexpr bool showLogicNonQuietOffer (bool knownLogic, bool heard, bool ready,
                                               bool activeOrDraining) noexcept
{
    return knownLogic && heard && ! ready && ! activeOrDraining;
}

inline juce::String logicAuVersionText (juce::uint32 version)
{
    return host_identity::reportedAuVersionPrefix + juce::String::toHexString (static_cast<juce::int64> (version)).paddedLeft ('0', 8);
}

// Message attribution only. It neither reads a device nor admits a host.
inline bool studioDeviceBufferNotice (unsigned wrapper, const char* name)
{
    if (name == nullptr || *name == '\0') return false;
   #if JUCE_MAC
    // AU must identify the actual named DAW. A hosting service is not a name grant.
    if (wrapper == 1) return juce::String::fromUTF8 (name).equalsIgnoreCase ("Studio Pro")
        || juce::String::fromUTF8 (name).equalsIgnoreCase ("Studio One");
   #endif
    if (wrapper != 2) return false;
    const auto raw = juce::String::fromUTF8 (name);
    const auto executable = raw.endsWithIgnoreCase (".exe") ? raw.dropLastCharacters (4) : raw;
    return executable.equalsIgnoreCase ("Studio Pro") || executable.equalsIgnoreCase ("Studio One");
}

// Failure attribution for a positively identified REAPER AU only; never
// authorizes a callback, a device buffer or a supported host row.
// Display/passive probe identification only; never accept it as geometry or pair admission.
inline bool cubaseVst3DeviceBufferNotice (unsigned wrapper, const char* name)
{
    if (wrapper != 2 || name == nullptr || *name == '\0') return false;
    auto executable = juce::String::fromUTF8 (name);
    if (executable.endsWithIgnoreCase (".exe")) executable = executable.dropLastCharacters (4);
    if (executable.equalsIgnoreCase ("Cubase")) return true;
    if (! executable.startsWithIgnoreCase ("Cubase")) return false;
    const auto version = executable.substring (6).trimStart();
    if (version.isEmpty() || version.startsWithChar ('.') || version.endsWithChar ('.')
        || version.contains ("..")) return false;
    return version.containsOnly ("0123456789.");
}

// Match the whole verified executable basename for a display diagnosis only.
inline bool sonarExecutableLabel (const juce::String& executable) noexcept
{
    return executable.equalsIgnoreCase ("Sonar") || executable.equalsIgnoreCase ("Cakewalk")
        || executable.equalsIgnoreCase ("Cakewalk Sonar");
}
inline bool windowsSonarDeviceBufferNotice (unsigned wrapper, const juce::String& executable) noexcept
{
   #if JUCE_WINDOWS
    return wrapper == 2 && sonarExecutableLabel (executable);
   #else
    juce::ignoreUnused (wrapper, executable);
    return false;
   #endif
}

inline bool sonarDeviceBufferNotice (unsigned wrapper, const char* name) noexcept
{
    if (wrapper != 2 || name == nullptr || *name == '\0') return false;
    const auto raw = juce::String::fromUTF8 (name);
    const auto executable = raw.endsWithIgnoreCase (".exe") ? raw.dropLastCharacters (4) : raw;
    return sonarExecutableLabel (executable);
}

// Phase-one product ingress: this arms an observation, not a measurement.
inline bool windowsStoppedGeometryObserver (unsigned wrapper, const char* executable)
{
   #if JUCE_WINDOWS
    return wrapper == 2 && (studioDeviceBufferNotice (wrapper, executable)
        || sonarDeviceBufferNotice (wrapper, executable)
        || cubaseVst3DeviceBufferNotice (wrapper, executable));
   #else
    juce::ignoreUnused (wrapper, executable);
    return false;
   #endif
}


inline bool reaperVst3DisplayName (unsigned wrapper, const juce::String& executable) noexcept
{
   #if JUCE_WINDOWS
    constexpr bool windows = true;
   #else
    constexpr bool windows = false;
   #endif
    return wrapper == 2 && reaperVst3HostLabel (executable.toRawUTF8(), windows);
}
inline bool reaperAuDeviceBufferNotice (unsigned wrapper, const char* name)
{
    return wrapper == 1 && name != nullptr && juce::String::fromUTF8 (name).equalsIgnoreCase ("REAPER");
}

// Diagnostic attribution only. A Developer executable is not a device,
// transport, plug-in signature or native-host admission witness.
inline bool proToolsAaxHostLabel (unsigned wrapper, const juce::String& executable) noexcept
{
    return wrapper == 3
        && (executable.equalsIgnoreCase ("Pro Tools") || executable.equalsIgnoreCase ("ProTools")
            || executable.equalsIgnoreCase ("Pro Tools Developer"));
}

// Names select only a local HAL client for diagnostics. The result is a
// different type from configured device I/O and can never authorize a route.
inline const char* macStoppedObservationFamily (unsigned wrapper, const juce::String& name) noexcept
{
    if (cubaseVst3DeviceBufferNotice (wrapper, name.toRawUTF8())) return "cubase_vst3";
    if (studioDeviceBufferNotice (wrapper, name.toRawUTF8())) return wrapper == 1 ? "studio_au" : "studio_vst3";
    if (reaperAuDeviceBufferNotice (wrapper, name.toRawUTF8())) return "reaper_au";
    if (proToolsAaxHostLabel (wrapper, name)) return "protools_aax";
    return nullptr;
}
inline bool macLocalDeviceProbeLabel (unsigned wrapper, const juce::String& name) noexcept
{
    if (macStoppedObservationFamily (wrapper, name)) return true;
    if (wrapper == 1) return logicAuName (name) || name == "Live";
    return wrapper == 2 && (name == "Live" || name.equalsIgnoreCase ("REAPER"));
}

// Attribution for an explicit no-recent-callback observation only. These
// names do not qualify any host, route, ABI, version, buffer or render clock.
inline const char* stoppedCallbackNotice (unsigned wrapper, const juce::String& executable) noexcept
{
    if (proToolsAaxHostLabel (wrapper, executable))
        return "BLOCKED AAX NO RECENT PROCESSING";
    if ((wrapper == 1 && executable.equalsIgnoreCase ("REAPER"))
        || reaperVst3DisplayName (wrapper, executable))
        return "BLOCKED REAPER NO RECENT PROCESSING";
   #if JUCE_MAC
    if (wrapper == 1 && studioDeviceBufferNotice (wrapper, executable.toRawUTF8()))
        return "BLOCKED STUDIO NO RECENT PROCESSING";
   #endif
    if (wrapper != 2) return nullptr;
    // Same display attribution for both missing callback and missing buffer.
    // This predicate is not the separate stopped-geometry gate.
    if (cubaseVst3DeviceBufferNotice (wrapper, executable.toRawUTF8()))
        return "BLOCKED CUBASE NO RECENT PROCESSING";
    if (studioDeviceBufferNotice (wrapper, executable.toRawUTF8()))
        return "BLOCKED STUDIO NO RECENT PROCESSING";
    if (sonarDeviceBufferNotice (wrapper, executable.toRawUTF8()))
        return "BLOCKED SONAR NO RECENT PROCESSING";
    return nullptr;
}
// Cubase keeps calling a track whose Monitor is off, but without its transport: to the user it is the
// same missing stopped processing, with the same first step.
inline const char* stoppedRouteNotice (PassiveObservation::ReadState why, unsigned wrapper, const juce::String& executable) noexcept
{
    using State = PassiveObservation::ReadState;
    return why == State::noRecentCallback
            || (why == State::transport && cubaseVst3DeviceBufferNotice (wrapper, executable.toRawUTF8()))
        ? stoppedCallbackNotice (wrapper, executable) : nullptr;
}
// Optional copy on the refused SIGNAL surface, never a reason to allow Start.
inline const char* windowsStoppedSignalAlternative (
    bool windows, unsigned mode, unsigned wrapper, const juce::String& app,
    const char* label, const char* rejection) noexcept
{
    if (! windows || mode != 2 || wrapper != 2) return nullptr;
    const bool reaper = reaperVst3HostLabel (app.toRawUTF8(), true);
    const bool studio = studioDeviceBufferNotice (wrapper, app.toRawUTF8());
    if (! (reaper || studio)) return nullptr;
    const std::string_view why = label ? label : "";
    if (why == "BLOCKED REAPER DEVICE BUFFER" || why == "BLOCKED STUDIO PRO DEVICE BUFFER")
        return "BLOCKED WIN SIGNAL BUFFER";
    if (why == "BLOCKED CLOCK" || why == "BLOCKED AU NO CALLBACK" || why == "BLOCKED AU RENDER CLOCK" || why == "BLOCKED AU POSITION"
        || why == "BLOCKED REAPER NO RECENT PROCESSING" || why == "BLOCKED STUDIO NO RECENT PROCESSING")
        return "BLOCKED WIN SIGNAL CLOCK";
    if (rejection && std::strcmp (rejection, "FAMILY") == 0
        && (why.empty() || why == "BLOCKED ADMISSION" || why == "BLOCKED REAPER FAMILY"))
        return "BLOCKED WIN SIGNAL FAMILY";
    return nullptr;
}

inline const char* nativePreparationBlock (const char* why, bool logicAu,
                                           unsigned wrapper = 0, const char* executable = nullptr) noexcept
{
    // Only the product owner can report a family rejection. A missing callback,
    // stale peer or unknown executable is not evidence of an unsupported format.
    if (why && std::strcmp (why, "FAMILY") == 0 && executable
        && (reaperAuDeviceBufferNotice (wrapper, executable)
            || reaperVst3DisplayName (wrapper, juce::String::fromUTF8 (executable))))
        return "BLOCKED REAPER FAMILY";
    if (why && std::strcmp (why, "PAIR_BUILD_MISMATCH") == 0) return "BLOCKED PRE POST BUILD MISMATCH";
    if (logicAu && why)
    {
        const auto is = [why] (const char* code) { return std::strcmp (why, code) == 0; };
        if (is ("ROUTE") || is ("OWNER_ROUTE")) return "BLOCKED LOGIC ROUTE";
        if (is ("PAIR_DUPLICATE_POST")) return "BLOCKED LOGIC DUPLICATE POST";
        if (is ("PAIR_DUPLICATE_PRE")) return "BLOCKED LOGIC DUPLICATE PRE";
        if (is ("PAIR_PRE_ABSENT")) return "BLOCKED PRE NOT RUNNING";
        if (is ("PAIR_MISSING_OR_BUSY"))
            return "BLOCKED LOGIC PRE";
        if (is ("HOST_FORMAT_OR_IDENTITY") || is ("HOST_WITNESS_OR_IDENTITY")
            || is ("FORMAT") || is ("PEER_MISSING") || is ("EXPORT") || is ("ABI"))
            return "BLOCKED IDENTITY";
    }
    // Preserve a registry fact on non-Logic hosts instead of replacing
    // it with the generic message which sent REAPER back to SOUND.
    return stoppedRegistryFeedback (why ? std::string_view (why) : std::string_view {});
}
}
