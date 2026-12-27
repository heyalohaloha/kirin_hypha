#include "WinHostWindowWatch.h"
#if defined (_WIN32)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <vector>

namespace hypha::app_compare
{
struct WinHostWindowWatch::Hook
{
    static std::vector<WinHostWindowWatch*>& armed() { static std::vector<WinHostWindowWatch*> all; return all; }
    static HHOOK& hook() noexcept { static HHOOK only = nullptr; return only; }

    // The host's own frame: it has a caption, no owner, and is the largest one
    // even when minimised. Plugin windows are owned by it.
    static HWND mainWindowOfThisThread() noexcept
    {
        struct Best { HWND window = nullptr; LONGLONG area = 0; } best;
        EnumThreadWindows (GetCurrentThreadId(), [] (HWND candidate, LPARAM out) -> BOOL
        {
            WINDOWPLACEMENT place {};
            place.length = sizeof (place);
            if (! IsWindowVisible (candidate) || GetWindow (candidate, GW_OWNER) != nullptr
                || (GetWindowLongPtrW (candidate, GWL_STYLE) & WS_CAPTION) != WS_CAPTION
                || ! GetWindowPlacement (candidate, &place)) return TRUE;
            const auto& r = place.rcNormalPosition;
            const auto area = LONGLONG (r.right - r.left) * LONGLONG (r.bottom - r.top);
            auto& found = *reinterpret_cast<Best*> (out);
            if (area > found.area) found = { candidate, area };
            return TRUE;
        }, reinterpret_cast<LPARAM> (&best));
        return best.window;
    }
    static LRESULT CALLBACK observe (int code, WPARAM sent, LPARAM data) noexcept
    {
        if (code == HC_ACTION && data)
        {
            const auto& message = *reinterpret_cast<const CWPSTRUCT*> (data);
            if (message.message == WM_DESTROY || (message.message == WM_ENDSESSION && message.wParam != 0))
                tell (message.hwnd);
        }
        return CallNextHookEx (nullptr, code, sent, data);
    }
};

void WinHostWindowWatch::arm() noexcept
{
    disarm();
    window = Hook::mainWindowOfThisThread();
    if (! window) return;
    try { Hook::armed().push_back (this); }
    catch (...) { window = nullptr; return; }
    if (! Hook::hook())
        Hook::hook() = SetWindowsHookExW (WH_CALLWNDPROC, &Hook::observe, nullptr, GetCurrentThreadId());
}

void WinHostWindowWatch::disarm() noexcept
{
    window = nullptr;
    auto& all = Hook::armed();
    all.erase (std::remove (all.begin(), all.end(), this), all.end());
    if (all.empty() && Hook::hook()) { UnhookWindowsHookEx (Hook::hook()); Hook::hook() = nullptr; }
}

void WinHostWindowWatch::tell (void* closed) noexcept
{
    try
    {
        const auto all = Hook::armed(); // the callback may disarm
        for (auto* watch : all)
            if (std::find (Hook::armed().begin(), Hook::armed().end(), watch) != Hook::armed().end()
                && watch->window == closed)
                watch->closing();
    }
    catch (...) {} // the next start of any POST still recovers
}
}
#endif
