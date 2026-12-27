#pragma once
#include <functional>
#include <optional>
#include <stdexcept>
#include <system_error>

namespace hypha::measure_open
{
inline bool hasSavedPath (const char* path) noexcept { return path != nullptr && path[0] != '\0'; }
template <typename NativePath, typename Decode>
std::optional<NativePath> savedNativePath (const char* path, Decode decode)
{
    if (! hasSavedPath (path)) return {};
    try
    {
        auto result = decode (path);
        if (result.empty()) return {};
        return result;
    }
    catch (const std::system_error&) { return {}; }
    catch (const std::range_error&) { return {}; }
}

// Only the editor's explicit action calls this bridge. The completion may run
// off the message thread; the editor returns it there before drawing.
void launchSavedFile (const char* path, std::function<void (bool)> completion);
}
