#pragma once

#include <juce_core/juce_core.h>

namespace hypha::host_identity
{
// Retain both native facts. AAX's certificate was measured against the fixed
// file version (all of its four components fit WORDs); VST3 Studio Pro needs
// the textual build number, which cannot fit in the fourth fixed WORD.
struct Identity { juce::String name, version, fileVersion; };

// Non-RT only. Read the main process executable, never the plugin DLL/bundle.
// macOS versions live in the containing app. Windows fixed WORDs can omit a
// build number: keep the complete FileVersion text separate from that fact.
Identity read (const juce::File& executable);
Identity current();

// Qualification inputs only; none of these observations grant measurement.
struct MeasureIdentity
{
    juce::String osBuild, processArchitecture, name, exactVersion;
    bool complete() const noexcept
    {
        return osBuild.isNotEmpty() && processArchitecture.isNotEmpty()
            && name.isNotEmpty() && exactVersion.isNotEmpty();
    }
};
MeasureIdentity currentForMeasure (bool aax);

// On Apple silicon macOS runs an Audio Unit in one of these processes, not inside Logic.
inline bool audioUnitHelper (const juce::String& name) noexcept
{
    return name == "AUHostingServiceXPC_arrow" || name == "AUHostingServiceXPC"
        || name == "AUHostingService" || name == "AUHostingCompatibilityService";
}
// The two that carry a native Audio Unit. The compatibility service (Rosetta) was never measured.
inline bool measuringAudioUnitHelper (const juce::String& name) noexcept
{
    return name == "AUHostingServiceXPC_arrow" || name == "AUHostingServiceXPC";
}
inline constexpr const char* reportedAuVersionPrefix = "AUHostVersion 0x";
// As ProductBlockMessage.h writes it from the DAW's own report: eight digits, never all zero.
inline bool reportedAuVersion (const juce::String& version) noexcept
{
    const auto digits = version.fromFirstOccurrenceOf (reportedAuVersionPrefix, false, false);
    return version.startsWith (reportedAuVersionPrefix) && digits.length() == 8
        && digits.containsOnly ("0123456789abcdef") && digits != "00000000";
}

// Does an offer made for `offered` belong to this running process? Normally all four facts agree.
// Inside macOS's helper the offer names the DAW and version that the DAW itself reported (signal/
// ProductControllerObserve.h). The helper's own file never shows them, so comparing the two refused
// every stopped measurement of Logic on Apple silicon (12-26). There the machine's two facts decide.
inline bool offerFitsProcess (const MeasureIdentity& offered, const MeasureIdentity& own) noexcept
{
    if (! offered.complete() || own.osBuild != offered.osBuild
        || own.processArchitecture != offered.processArchitecture) return false;
    if (audioUnitHelper (own.name))
        return measuringAudioUnitHelper (own.name) && offered.name == "Logic Pro"
            && reportedAuVersion (offered.exactVersion);
    return own.name == offered.name && own.exactVersion == offered.exactVersion;
}
#if JUCE_MAC
// The version a saved measurement names: the DAW's, never an unfilled template.
juce::String measuredVersion (const juce::File& executable);
#endif
#ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
// Test processors only: the certified DAW a registry test offers stands for this process too.
inline const MeasureIdentity* measureIdentityForTest = nullptr;
#endif
}
