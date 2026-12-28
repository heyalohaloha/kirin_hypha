// Windows implementation fragment, included only from the owning .cpp file(s).
#pragma once
#if defined (_WIN32)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include "PostAppWinCapture.h"
#include "WinMinimizedAppPolicy.h"
#include "WinPrivateTreeProof.h"
#include <windows.h>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <utility>
#include <vector>

#if defined (_MSC_VER)
 #pragma comment (lib, "dwmapi.lib")
#endif

namespace hypha::app_compare::win_running
{
// Listing worker only. No window captions, paths, command lines or application
// inventory are persisted. A window is eligibility evidence, not an audio grant.
inline DWORD windowPid (HWND window) noexcept
{
    DWORD id = 0;
    return window && GetWindowThreadProcessId (window, &id) ? id : 0;
}
inline bool isClass (HWND window, const wchar_t* expected) noexcept
{
    wchar_t name[96] {};
    return GetClassNameW (window, name, 96) > 0 && std::wcscmp (name, expected) == 0;
}
inline bool eligibleWindow (HWND window) noexcept
{
    if (! window || ! IsWindowVisible (window) || GetAncestor (window, GA_ROOT) != window
        || window == GetShellWindow() || window == GetDesktopWindow()) return false;
    const auto style = GetWindowLongPtrW (window, GWL_STYLE);
    const auto ex = GetWindowLongPtrW (window, GWL_EXSTYLE);
    if (! (style & WS_VISIBLE) || (style & WS_CHILD)
        || (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))
        || (GetWindow (window, GW_OWNER) && ! (ex & WS_EX_APPWINDOW))) return false;
    DWORD cloak = 0;
    RECT rect {};
    const auto knownCloak = SUCCEEDED (DwmGetWindowAttribute (window, DWMWA_CLOAKED, &cloak, sizeof (cloak)));
    const bool positive = GetWindowRect (window, &rect) && rect.right > rect.left && rect.bottom > rect.top;
    return win_minimized::visibleGeometry(true, true, false, knownCloak, cloak != 0, positive, IsIconic(window) != FALSE);
}

struct Window
{
    HWND frame = nullptr, child = nullptr;
    DWORD owner = 0, pid = 0;
    bool needsPackagedResolution = false;
    std::uint64_t frameBirth {};
    bool frameCurrent() const noexcept { return eligibleWindow(frame) && windowPid(frame)==owner; }
    bool current() const noexcept
    {
        return pid > 1 && frameCurrent()
            && (needsPackagedResolution ? pid != owner && frameBirth && IsIconic(frame) != FALSE
                : child == nullptr ? owner == pid
                                 : IsWindowVisible (child) && GetAncestor (child, GA_ROOT) == frame
                                   && windowPid (child) == pid);
    }
};
struct Hosted
{
    Window app;
    bool ambiguous = false;
};
inline BOOL CALLBACK coreWindow (HWND child, LPARAM payload) noexcept
{
    auto& state = *reinterpret_cast<Hosted*> (payload);
    if (! IsWindowVisible (child) || GetAncestor (child, GA_ROOT) != state.app.frame
        || ! isClass (child, L"Windows.UI.Core.CoreWindow")) return TRUE;
    const auto pid = windowPid (child);
    if (pid <= 1 || pid == state.app.owner) return TRUE;
    if (state.app.child && state.app.pid != pid)
    {
        state.ambiguous = true;
        return FALSE;
    }
    state.app.child = child;
    state.app.pid = pid;
    return TRUE;
}
inline BOOL CALLBACK collectWindow (HWND frame, LPARAM payload) noexcept
{
    if (! eligibleWindow (frame)) return TRUE;
    const auto owner = windowPid (frame);
    if (owner <= 1 || owner == GetCurrentProcessId()) return TRUE;
    Hosted found { { frame, nullptr, owner, owner }, false };
    // On some Windows versions a packaged app lives under a shared frame.
    // Never select that broker or guess among unrelated child processes.
    if (isClass (frame, L"ApplicationFrameWindow"))
    {
        EnumChildWindows (frame, coreWindow, reinterpret_cast<LPARAM> (&found));
        if (found.ambiguous) return TRUE;
        if (found.app.child == nullptr)
        {
            // Unresolved minimized shared frame is only a listing candidate.
            // It is not a source; the worker must prove a unique packaged app.
            if (! IsIconic(frame)) return TRUE;
            found.app.needsPackagedResolution = true;
        }
    }
    if (!(found.app.needsPackagedResolution ? found.app.frameCurrent() : found.app.current())) return TRUE;
    try { reinterpret_cast<std::vector<Window>*> (payload)->push_back (found.app); }
    catch (...) { return FALSE; } // never unwind through a native callback
    return TRUE;
}
inline std::vector<Window> visibleWindows (bool& complete)
{
    std::vector<Window> windows;
    complete = EnumWindows (collectWindow, reinterpret_cast<LPARAM> (&windows)) != FALSE;
    if (! complete) windows.clear();
    return windows;
}

inline bool thisSession (DWORD pid) noexcept
{
    DWORD ours = 0, theirs = 0;
    return ProcessIdToSessionId (GetCurrentProcessId(), &ours)
        && ProcessIdToSessionId (pid, &theirs) && ours != 0 && ours == theirs;
}

struct Exclusions
{
    const DWORD shell = windowPid (GetShellWindow());
    juce::String systemRoot, host;
    Exclusions()
    {
        std::array<wchar_t, MAX_PATH + 2> path {};
        const auto capacity = static_cast<UINT> (path.size());
        const auto n = GetWindowsDirectoryW (path.data(), capacity);
        if (n && n < capacity) systemRoot = juce::String (path.data(), static_cast<std::size_t> (n)) + "\\";
        std::vector<wchar_t> image (32768);
        const auto length = GetModuleFileNameW (nullptr, image.data(), static_cast<DWORD> (image.size()));
        if (length && length < image.size()) host = juce::String (image.data(), static_cast<std::size_t> (length));
    }
    bool excludes (DWORD pid, const juce::String& path) const
    {
        if (pid <= 1 || pid == shell || pid == GetCurrentProcessId()
            || path.isEmpty() || path.equalsIgnoreCase (host)
            || (systemRoot.isNotEmpty() && path.startsWithIgnoreCase (systemRoot))) return true;
        auto name = path.fromLastOccurrenceOf ("\\", false, false).toLowerCase();
        if (name.endsWith (".exe")) name = name.dropLastCharacters (4);
        if (name.isEmpty()) return true;
        // The host above is excluded regardless of its branding. Also omit
        // known DAWs running separately, shell brokers and Hypha helpers.
        for (const auto* exact : { "system", "explorer", "applicationframehost", "runtimebroker",
                                   "shellexperiencehost", "searchhost", "startmenuexperiencehost",
                                   "textinputhost", "systemsettings", "audiodg", "sihost", "dwm",
                                   "conhost", "fl", "fl64", "fl64 (scaled)", "fl (scaled)" })
            if (name == exact) return true;
        for (const auto* stem : { "reaper", "protools", "pro tools", "cubase", "nuendo",
                                  "wavelab", "studio one", "ableton live", "bitwig studio",
                                  "cakewalk", "sonar", "logic pro", "reason", "mixbus",
                                  "samplitude", "sequoia", "adobe audition", "audacity",
                                  "ardour", "luna", "waveform", "kirin hypha", "kirinhypha", "hypha" })
        {
            if (! name.startsWith (stem)) continue;
            const auto tail = name.substring (juce::String (stem).length());
            if (tail.isEmpty()) return true;
            const auto next = tail[0];
            if ((next >= '0' && next <= '9') || next == ' ' || next == '.'
                || next == '-' || next == '_') return true;
        }
        return name.startsWith ("hyphaapp") || name.startsWith ("hyphahelper")
            || name.startsWith ("kirinhypha") || name.startsWith ("kirin hypha");
    }
};

struct Identity { DWORD pid; std::uint64_t birth; };
struct Row
{
    WinAppSource source;
    Window window;
    bool active = false;
};

// Some apps render in a child process without its own visible window. Only
// retain numeric parent links; use them for ranking, never for capture identity.
struct Link { DWORD pid, parent; };
inline std::vector<Link> parentLinks()
{
    struct Snapshot
    {
        HANDLE h = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);
        ~Snapshot() { if (h != INVALID_HANDLE_VALUE) CloseHandle (h); }
    } snap;
    if (snap.h == INVALID_HANDLE_VALUE) return {};
    std::vector<Link> links;
    PROCESSENTRY32W entry {};
    entry.dwSize = sizeof (entry);
    if (Process32FirstW (snap.h, &entry))
    {
        do { links.push_back ({ entry.th32ProcessID, entry.th32ParentProcessID }); }
        while (Process32NextW (snap.h, &entry));
        if (GetLastError()!=ERROR_NO_MORE_FILES) links.clear(); // partial tree is not proof
    }
    return links;
}

template <class ReadBirth>
void rank (std::vector<Row>& rows, const std::vector<Identity>& active, DWORD shell, ReadBirth readBirth)
{
    if (rows.empty()) return;
    bool loaded = false;
    std::vector<Link> links;
    for (auto leaf : active)
    {
        for (unsigned depth = 0; depth < 24 && leaf.pid > 1 && leaf.pid != shell; ++depth)
        {
            if (!leaf.birth || readBirth(leaf.pid)!=leaf.birth) break;
            const auto row = std::find_if (rows.begin(), rows.end(), [leaf] (const Row& r)
                                          { return r.source.pid == leaf.pid; });
            if (row != rows.end())
            {
                if (row->source.birth100ns == leaf.birth) row->active = true;
                break;
            }
            if (! loaded) { links = parentLinks(); loaded = true; }
            const auto parent = win_tree::provenParent(leaf,links,readBirth,GetCurrentProcessId(),shell);
            if (!parent) break; // unknown, duplicate or recycled; no guessed rank
            leaf = *parent;
        }
    }
    std::stable_sort (rows.begin(), rows.end(), [] (const Row& left, const Row& right)
    {
        if (left.active != right.active) return left.active;
        if (const auto order = left.source.name.compareIgnoreCase (right.source.name); order != 0) return order < 0;
        if (left.source.pid != right.source.pid) return left.source.pid < right.source.pid;
        return left.source.birth100ns < right.source.birth100ns;
    });
}
}
#endif
