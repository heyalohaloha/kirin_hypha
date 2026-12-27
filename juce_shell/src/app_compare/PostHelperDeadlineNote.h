#pragma once
#include <cstdio>
#if defined(__APPLE__)
 #include <os/log.h>
#endif

namespace hypha::app_compare
{
// Which wait ended an APP comparison on the Mac. A DAW discards its plug-ins' stderr, so the line also
// goes to the system log, where it can be read afterwards:
//   log show --last 1d --predicate 'eventMessage CONTAINS "Hypha APP deadline"'
// A fixed stage word only (no app, PID, audio, path or account). Worker only, never the audio thread.
inline void noteAppDeadline (const char* stage) noexcept
{
    std::fprintf (stderr, "Hypha APP deadline stage=%s\n", stage);
   #if defined(__APPLE__)
    os_log (OS_LOG_DEFAULT, "Hypha APP deadline stage=%{public}s", stage);
   #endif
}
}
