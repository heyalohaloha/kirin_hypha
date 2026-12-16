// Windows implementation fragment, included only from the owning .cpp file(s).
#pragma once
#if defined (_WIN32)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include "PostAppWinCapture.h"
#include <windows.h>
#include <appmodel.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <knownfolders.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <memory>
#include <mutex>

namespace hypha::app_compare::win_identity
{
using Microsoft::WRL::ComPtr;

// Only the existing background listing worker (COM already initialised) talks to
// AppsFolder. Never keep a shell item, process handle, title or AUMID in the cache.
struct Pixels
{
    static constexpr int side = 64;
    int width = 0, height = 0;
    bool straight = false;
    std::array<BYTE, side * side * 4> bgra {};
};

inline std::shared_ptr<const Pixels> readPixels (IShellItem* item)
{
    ComPtr<IShellItemImageFactory> factory;
    if (FAILED (item->QueryInterface (IID_PPV_ARGS (factory.GetAddressOf()))) || ! factory)
        return {};
    struct Bitmap
    {
        HBITMAP h = nullptr;
        ~Bitmap() { if (h) DeleteObject (h); }
    } bitmap;
    const SIZE requested { Pixels::side, Pixels::side };
    if (FAILED (factory->GetImage (requested, SIIGBF_ICONONLY, &bitmap.h)) || ! bitmap.h)
        return {};
    DIBSECTION section {};
    const int count = GetObjectW (bitmap.h, sizeof (section), &section);
    const bool dib = count == static_cast<int> (sizeof (DIBSECTION));
    const auto& bm = section.dsBm;
    if ((! dib && count != static_cast<int> (sizeof (BITMAP)))
        || bm.bmPlanes != 1 || bm.bmBitsPixel != 32
        || bm.bmWidth < 32 || bm.bmHeight < 32
        || bm.bmWidth > Pixels::side || bm.bmHeight > Pixels::side) return {};
    auto pixels = std::make_shared<Pixels>();
    pixels->width = static_cast<int> (bm.bmWidth);
    pixels->height = static_cast<int> (bm.bmHeight);
    if (dib)
    {
        // Preserve the shell DIB's alpha. GDI conversion of a bitmap may
        // discard the reserved high byte. Accept only standard BGRA layouts.
        const auto& header = section.dsBmih;
        const auto* masks = section.dsBitfields;
        const bool rgb = header.biCompression == BI_RGB
            || (header.biCompression == BI_BITFIELDS && masks[0] == 0x00ff0000u
                && masks[1] == 0x0000ff00u && masks[2] == 0x000000ffu);
        if (! rgb || ! bm.bmBits || header.biWidth != bm.bmWidth
            || (header.biHeight != bm.bmHeight && header.biHeight != -bm.bmHeight)
            || bm.bmWidthBytes != 4 * bm.bmWidth || ! GdiFlush()) return {};
        const auto stride = static_cast<std::size_t> (bm.bmWidthBytes);
        const auto* bits = static_cast<const BYTE*> (bm.bmBits);
        for (int y = 0; y < pixels->height; ++y)
        {
            const int row = header.biHeight < 0 ? y : pixels->height - 1 - y;
            std::memcpy (pixels->bgra.data() + stride * y, bits + stride * row, stride);
        }
    }
    else
    {
        struct DC
        {
            HDC h = CreateCompatibleDC (nullptr);
            ~DC() { if (h) DeleteDC (h); }
        } dc;
        if (! dc.h) return {};
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
        info.bmiHeader.biWidth = bm.bmWidth;
        info.bmiHeader.biHeight = -bm.bmHeight; // request top-down BGRA
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        if (GetDIBits (dc.h, bitmap.h, 0, static_cast<UINT> (bm.bmHeight),
                       pixels->bgra.data(), &info, DIB_RGB_COLORS) != pixels->height) return {};
    }
    bool visible = false;
    for (int i = 0; i < pixels->width * pixels->height; ++i)
    {
        const auto* p = pixels->bgra.data() + 4 * i;
        if (p[3] == 0) continue;
        visible = true;
        // Ordinary shell icons are premultiplied. Do not unpremultiply a
        // bitmap with colour channels that already exceed its visible alpha.
        if (p[0] > p[3] || p[1] > p[3] || p[2] > p[3]) pixels->straight = true;
    }
    if (! visible) return {};
    return pixels;
}

struct Slot
{
    std::uint32_t pid = 0;
    std::uint64_t birth = 0;
    std::shared_ptr<const Pixels> pixels;
};
struct Cache
{
    std::mutex lock;
    std::array<Slot, 64> slots {};
    std::size_t next = 0;
};
inline Cache& cache()
{
    static Cache instance;
    return instance;
}

inline void remember (const Slot& slot)
{
    auto& c = cache();
    const std::lock_guard<std::mutex> guard (c.lock);
    for (auto& s : c.slots)
    {
        if (s.pid != slot.pid) continue;
        // The two icon callers supply only a PID. If two generations have
        // appeared, prefer a cache miss on both until this slot rotates out.
        if (s.birth != slot.birth) s = { slot.pid, 0, {} };
        else s = slot;
        return;
    }
    c.slots[c.next] = slot;
    c.next = (c.next + 1) % c.slots.size();
}

struct Identity
{
    juce::String title;
    bool desktop = false; // unknown package state is not proof of desktop
};

inline Identity resolve (HANDLE process, std::uint32_t pid, std::uint64_t birth) noexcept
{
    UINT32 chars = 0;
    const auto state = GetPackageFullName (process, &chars, nullptr);
    if (state == APPMODEL_ERROR_NO_PACKAGE) return { {}, true };
    if (state != ERROR_INSUFFICIENT_BUFFER || chars < 2) return {};

    // Ask only for this process's relative packaged ID, not an app inventory,
    // a path, URI, command or free-form shell parsing name.
    std::array<wchar_t, 256> id {};
    chars = 0;
    if (GetApplicationUserModelId (process, &chars, nullptr) != ERROR_INSUFFICIENT_BUFFER
        || chars < 4 || chars > id.size()) return {};
    const auto capacity = chars;
    if (GetApplicationUserModelId (process, &chars, id.data()) != ERROR_SUCCESS
        || chars != capacity || id[chars - 1] != 0 || std::wcslen (id.data()) != chars - 1)
        return {};
    const auto* split = std::wcschr (id.data(), L'!');
    if (! split || split == id.data() || ! split[1] || std::wcschr (split + 1, L'!')
        || std::wcspbrk (id.data(), L"\\/:*?\"<>|\r\n\t")) return {};

    ComPtr<IShellItem> apps, item;
    if (FAILED (SHGetKnownFolderItem (FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr,
                                      IID_PPV_ARGS (apps.GetAddressOf()))) || ! apps
        || FAILED (SHCreateItemFromRelativeName (apps.Get(), id.data(), nullptr,
                                                 IID_PPV_ARGS (item.GetAddressOf()))) || ! item)
        return {};
    Identity result;
    struct Label
    {
        PWSTR text = nullptr;
        ~Label() { CoTaskMemFree (text); }
    } label;
    try
    {
        if (SUCCEEDED (item->GetDisplayName (SIGDN_NORMALDISPLAY, &label.text)) && label.text)
        {
            const auto name = juce::String (label.text).trim();
            if (name.isNotEmpty() && ! name.containsIgnoreCase ("ms-resource:")
                && ! name.startsWith ("@{") && ! name.containsAnyOf ("\r\n\t") && name != juce::String (id.data()))
                result.title = name;
        }
    }
    catch (...) {} // a missing title does not discard an independently usable icon
    try
    {
        auto image = readPixels (item.Get());
        if (WaitForSingleObject (process, 0) != WAIT_TIMEOUT) return {};
        if (image) remember ({ pid, birth, image });
    }
    catch (...) {} // keep the title and the original desktop icon fallback
    return result;
}

// UI: touch no shell item. Snapshot the pixels under the lock, then recheck
// the source and resize outside it. Never treat display identity as audio proof.
inline juce::Image cachedIcon (std::int64_t pid, int size) noexcept
{
    if (pid <= 1 || pid > INT_MAX || size < 1 || size > 256) return {};
    try
    {
        Slot saved;
        {
            auto& c = cache();
            const std::lock_guard<std::mutex> guard (c.lock);
            for (const auto& s : c.slots)
                if (s.pid == static_cast<std::uint32_t> (pid)) { saved = s; break; }
        }
        if (! saved.pixels || ! winCurrentSource ({ saved.pid, saved.birth, {} })) return {};
        const auto& src = *saved.pixels;
        const int side = (std::max) (src.width, src.height);
        juce::Image icon (juce::Image::ARGB, side, side, true, juce::SoftwareImageType());
        if (! icon.isValid()) return {};
        {
            juce::Image::BitmapData target (icon, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < src.height; ++y)
                for (int x = 0; x < src.width; ++x)
                {
                    const auto* p = src.bgra.data() + 4 * (y * src.width + x);
                    const int alpha = p[3];
                    if (! alpha) continue;
                    const auto channel = [&] (int value)
                    {
                        return static_cast<BYTE> (src.straight ? value :
                            (std::min) (255, (value * 255 + alpha / 2) / alpha));
                    };
                    target.setPixelColour (x + (side - src.width) / 2, y + (side - src.height) / 2,
                        juce::Colour::fromRGBA (channel (p[2]), channel (p[1]), channel (p[0]), p[3]));
                }
        }
        return icon.rescaled (size, size);
    }
    catch (...) { return {}; }
}
}
#endif
