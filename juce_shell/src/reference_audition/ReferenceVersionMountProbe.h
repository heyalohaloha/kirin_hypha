#pragma once

#include "ReferenceVersionReattachIntent.h"

namespace hypha::reference_audition
{
inline bool windowsReattachMountReused (const ReferenceMountObservation& previous,
                                       bool completeOldGuidMissing, const juce::String& observedGuid) noexcept
{
    return previous.valid() && completeOldGuidMissing && observedGuid.isNotEmpty()
        && !previous.fsId.equalsIgnoreCase(observedGuid);
}
#if JUCE_WINDOWS
ReferenceMountObservation rememberWindowsVersionMount (
    const juce::String& absolutePath, const juce::String& verifiedSerial);
bool windowsVersionVolumeAbsent (const ReferenceMountObservation& previous);
#endif
}
