#pragma once
#include <string>
#include <string_view>

namespace hypha::measure_file
{
// Windows' length extension for already absolute, normalized ordinary local
// paths only. Relative, UNC/device and ambiguous components retain precisely
// their old behavior. This cannot advance an earlier path or write check.
inline std::wstring ordinaryLocalInstallPath (std::wstring_view path)
{
    const auto letter = [](wchar_t x) { return (x >= L'A' && x <= L'Z') || (x >= L'a' && x <= L'z'); };
    if (path.size() < 260 || ! letter (path[0]) || path[1] != L':' || path[2] != L'\\'
        || path.find_first_of (L"/:*?\"<>|", 3) != path.npos)
        return std::wstring (path);
    for (auto start = std::size_t {3}; start < path.size();)
    {
        const auto slash = path.find (L'\\', start);
        const auto component = path.substr (start, slash == path.npos ? slash : slash - start);
        if (component.empty() || component.back() == L'.' || component.back() == L' ')
            return std::wstring (path);
        // Control characters are not ordinary Win32 path components.
        // Keep their existing classification; do not promote to the extended namespace.
        for (const auto ch : component)
            if (ch >= 0 && ch < 0x20) return std::wstring (path);
        // A traditional reserved device basename must not change meaning in
        // the extended namespace, even with a file extension.
        auto base = component.substr (0, component.find (L'.'));
        while (! base.empty() && base.back() == L' ') base.remove_suffix (1);
        std::wstring upper (base);
        for (auto& ch : upper) if (ch >= L'a' && ch <= L'z') ch -= L'a' - L'A';
        if (upper == L"CON" || upper == L"PRN" || upper == L"AUX" || upper == L"NUL"
            || upper == L"CONIN$" || upper == L"CONOUT$"
            || (upper.size() == 4 && (upper.compare (0, 3, L"COM") == 0 || upper.compare (0, 3, L"LPT") == 0)
                && ((upper[3] >= L'0' && upper[3] <= L'9') || upper[3] == L'¹' || upper[3] == L'²' || upper[3] == L'³')))
            return std::wstring (path);
        if (slash == path.npos) break;
        start = slash + 1;
    }
    if (path.back() == L'\\' || path.find (L'\0') != path.npos) return std::wstring (path);
    return LR"(\\?\)" + std::wstring (path);
}
}
