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
}
#if JUCE_WINDOWS
#include <array>
#include <windows.h>

namespace hypha::reference_audition
{
    // Worker only. A Windows volume GUID survives a change of drive letter.
    // Never turn a failure to enumerate, or failure to open one WAV, into removal evidence.
    inline ReferenceMountObservation rememberWindowsVersionMount (
        const juce::String& absolutePath, const juce::String& verifiedSerial)
    {
        std::array<wchar_t, MAX_PATH + 1> mount {}, guid {};
        if (absolutePath.startsWith ("\\\\")
            || !GetVolumePathNameW (absolutePath.toWideCharPointer(), mount.data(), static_cast<DWORD> (mount.size()))
            || GetDriveTypeW (mount.data()) == DRIVE_REMOTE
            || !GetVolumeNameForVolumeMountPointW (mount.data(), guid.data(), static_cast<DWORD> (guid.size())))
            return {};
        DWORD actual = 0;
        if (!GetVolumeInformationW (mount.data(), nullptr, 0, &actual, nullptr, nullptr, nullptr, 0)
            || juce::String (std::to_string (static_cast<std::uint64_t> (actual))) != verifiedSerial)
            return {};
        return { juce::String (mount.data()).toLowerCase(), juce::String (guid.data()).toLowerCase() };
    }

    inline bool windowsVersionVolumeAbsent (const ReferenceMountObservation& previous)
    {
        if (!previous.valid()) return false;
        std::array<wchar_t, MAX_PATH + 1> guid {};
        const auto list = FindFirstVolumeW (guid.data(), static_cast<DWORD> (guid.size()));
        if (list == INVALID_HANDLE_VALUE) return false;
        bool absent = false;
        do
        {
            if (previous.fsId.equalsIgnoreCase (juce::String (guid.data()))) break;
            if (!FindNextVolumeW (list, guid.data(), static_cast<DWORD> (guid.size())))
            { absent = GetLastError() == ERROR_NO_MORE_FILES; break; }
        } while (true);
        FindVolumeClose (list);
        if (!absent) return false;
        if (GetVolumeNameForVolumeMountPointW (previous.path.toWideCharPointer(), guid.data(),
                                               static_cast<DWORD> (guid.size())))
            return windowsReattachMountReused(previous, absent, juce::String(guid.data()));
        const auto error = GetLastError();
        return error == ERROR_PATH_NOT_FOUND || error == ERROR_FILE_NOT_FOUND
            || error == ERROR_INVALID_DRIVE || error == ERROR_NOT_READY;
    }
}
#endif
