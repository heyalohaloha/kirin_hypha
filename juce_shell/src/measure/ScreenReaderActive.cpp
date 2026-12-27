#include "ScreenReaderActive.h"

#include <juce_core/juce_core.h>
#if JUCE_MAC
 #include <objc/message.h>
 #include <objc/runtime.h>
#elif JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace hypha::measure_face::current_item
{
bool screenReaderActive() noexcept
{
   #if JUCE_MAC
    // NSWorkspace.isVoiceOverEnabled is a read-only public selector. A missing
    // selector on an older installation is not evidence of an active reader.
    auto* workspaceClass = objc_getClass ("NSWorkspace");
    if (workspaceClass == nullptr) return false;
    const auto workspace = reinterpret_cast<id (*) (id, SEL)> (objc_msgSend)
        (reinterpret_cast<id> (workspaceClass), sel_registerName ("sharedWorkspace"));
    const auto query = sel_registerName ("isVoiceOverEnabled");
    using Responds = BOOL (*) (id, SEL, SEL);
    if (!workspace || !reinterpret_cast<Responds> (objc_msgSend)
          (workspace, sel_registerName ("respondsToSelector:"), query)) return false;
    return reinterpret_cast<BOOL (*) (id, SEL)> (objc_msgSend) (workspace, query) != 0;
   #elif JUCE_WINDOWS
    // NVDA exposes the Win32 screen-reader flag. JUCE additionally checks for
    // consumers of accessibility before its low-priority announcement.
    BOOL running = FALSE;
    return ::SystemParametersInfoW (SPI_GETSCREENREADER, 0, &running, 0) && running != FALSE;
   #else
    return false;
   #endif
}
}
