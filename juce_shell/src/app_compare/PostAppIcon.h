#pragma once

#include <cstdint>
#include <array>
#include <juce_graphics/juce_graphics.h>

namespace hypha::app_compare
{
#if defined (__APPLE__)
// AppKit service does not link JUCE. The bridge is UI-only, sized and ephemeral.
bool postAppIconPixels (std::int64_t pid, int size, std::uint8_t* rgba);
inline juce::Image postAppIcon (std::int64_t pid, int size)
{
    if (pid <= 1 || size < 1 || size > 64) return {};
    std::array<std::uint8_t, 64 * 64 * 4> bytes {};
    if (! postAppIconPixels (pid, size, bytes.data())) return {};
    juce::Image icon (juce::Image::ARGB, size, size, true);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
        {
            const auto* p = bytes.data() + 4 * (y * size + x);
            const auto channel = [p] (int v) {
                return static_cast<juce::uint8> (p[3] ? juce::jmin (255, (v * 255 + p[3] / 2) / p[3]) : 0);
            };
            icon.setPixelAt (x, y, juce::Colour (channel (p[0]), channel (p[1]), channel (p[2]), p[3]));
        }
    return icon;
}
#else
juce::Image postAppIcon (std::int64_t pid, int size);
#endif
}
