#if defined (_WIN32)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include "PostAppWinCapture.h"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cstring>
#include "PostAppWinAppIdentity.cpp.inc"

namespace hypha::app_compare
{
juce::Image postAppIcon (std::int64_t pid, int size)
{
    if (size < 1 || size > 256) return {};
    if (auto icon = win_identity::cachedIcon (pid, size); icon.isValid()) return icon;
    const auto path = winAppPath (pid);
    if (path.isEmpty()) return {};
    SHFILEINFOW native {};
    if (! SHGetFileInfoW (path.toWideCharPointer(), 0, &native, sizeof (native),
                          SHGFI_ICON | (size <= 16 ? SHGFI_SMALLICON : SHGFI_LARGEICON))
        || ! native.hIcon) return {};
    struct Icon { HICON h; ~Icon() { DestroyIcon (h); } } icon { native.hIcon };
    struct DC { HDC h = CreateCompatibleDC (nullptr); ~DC() { if (h) DeleteDC (h); } } dc;
    if (! dc.h) return {};
    BITMAPINFO info {};
    info.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size * 2;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    const auto dib = CreateDIBSection (dc.h, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (! dib) return {};
    struct ImageHandle { HBITMAP h; ~ImageHandle() { DeleteObject (h); } } imageHandle { dib };
    if (! bits) return {};
    auto previous = SelectObject (dc.h, dib);
    if (! previous || previous == HGDI_ERROR) return {};
    // Render over both black and white. This also reconstructs alpha for
    // legacy mask icons whose device-independent alpha byte is always zero.
    auto* bytes = static_cast<BYTE*> (bits);
    for (int y = 0; y < size; ++y)
    {
        std::memset (bytes + y * size * 8, 0, size * 4);
        std::memset (bytes + y * size * 8 + size * 4, 255, size * 4);
    }
    const auto draw = [&] (int x) { return DrawIconEx (dc.h, x, 0, icon.h, size, size, 0, nullptr, DI_NORMAL); };
    const bool painted = draw (0) && draw (size) && GdiFlush();
    SelectObject (dc.h, previous);
    if (! painted) return {};
    juce::Image image (juce::Image::ARGB, size, size, true, juce::SoftwareImageType());
    juce::Image::BitmapData target (image, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
        {
            const auto* dark = bytes + y * size * 8 + x * 4;
            const auto* light = dark + size * 4;
            const int alpha = std::clamp (255 + dark[1] - light[1], 0, 255);
            const auto channel = [alpha] (int v)
            {
                return static_cast<BYTE> (alpha ? (std::min) (255, (v * 255 + alpha / 2) / alpha) : 0);
            };
            target.setPixelColour (x, y, juce::Colour::fromRGBA (
                channel (dark[2]), channel (dark[1]), channel (dark[0]), static_cast<BYTE> (alpha)));
        }
    return image;
}
}
#endif
