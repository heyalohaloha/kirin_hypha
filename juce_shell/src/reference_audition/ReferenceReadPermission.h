#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <cerrno>

// macOS asks once whether an app may read Documents, Desktop, Downloads or another disk. The app is the
// DAW, also when macOS runs the plug-in in its own helper. After "Don't Allow" the file is still listed
// with its size and dates, but every open is refused with EPERM and no retry helps: only System Settings
// does. Until 12-26 this read as a busy file, and B said "verifying" for as long as anyone waited.
namespace hypha::reference_audition
{
inline constexpr const char* sourceReadBlocked = "reference_source_read_blocked";
// The same, when macOS has allowed the file again before the answer was given: pressing again is enough.
inline constexpr const char* sourceReadInterrupted = "reference_source_read_interrupted";

// The name of a failed read, from the errno of the open that failed (0: it opened, or nothing is known).
// Never by opening the file a second time: that would ask again and could get another answer.
inline juce::String readFailureName (int openError)
{
   #if JUCE_MAC
    if (openError == EPERM) return sourceReadBlocked; // a missing file is ENOENT, file permissions are EACCES
   #else
    juce::ignoreUnused (openError);
   #endif
    return "reference_source_read_failed";
}
// The file could not be read. That says nothing about its bytes, so it is looked at again and never kept.
inline bool unreadSource (const juce::String& failure)
{ return failure == "reference_source_read_failed" || failure == sourceReadBlocked; }

#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
inline std::atomic<int> sourceOpenErrorForTest { 0 }; // macOS's refusal cannot be arranged by a test
inline std::atomic<juce::int64> sourceOpenErrorFileForTest { 0 }; // hashCode64 of the only path refused; 0: every one
#endif
}
