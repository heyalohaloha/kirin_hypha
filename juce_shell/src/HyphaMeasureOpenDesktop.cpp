#include "HyphaMeasureOpenPlatform.h"
#if defined (_WIN32)
 #include <windows.h>
 #include <shellapi.h>
 #include <shlwapi.h>
 #include <cstdint>
 #include <filesystem>
#endif

namespace hypha::measure_open
{
void launchSavedFile (const char* path, std::function<void (bool)> completion)
{
   #if defined (_WIN32)
    wchar_t progId[128] {};
    DWORD length = sizeof (progId) / sizeof (progId[0]);
    // Refuse an absent or unrelated association instead of letting Windows
    // show "Choose an app", or sending the document to another viewer.
    if (AssocQueryStringW (ASSOCF_NONE, ASSOCSTR_PROGID, L".hyphameasure", nullptr,
                           progId, &length) != S_OK
        || CompareStringOrdinal (progId, -1, L"KirinOS.HyphaMeasure", -1, TRUE) != CSTR_EQUAL)
    {
        completion (false);
        return;
    }
    const auto native = std::filesystem::u8path (path);
    const auto opened = ShellExecuteW (nullptr, L"open", native.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    completion (reinterpret_cast<std::intptr_t> (opened) > 32);
   #else
    (void) path;
    completion (false);
   #endif
}
}
