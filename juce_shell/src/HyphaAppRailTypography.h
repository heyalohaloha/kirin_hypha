#pragma once

namespace hypha::reference_ui::app_rail
{
inline constexpr int minLabelHeight = 10, maxLabelHeight = 13;
constexpr int minimumForWidth (int width) noexcept { return width >= 500 ? 15 : minLabelHeight; }
constexpr int maximumForWidth (int width) noexcept { return width >= 500 ? 17 : maxLabelHeight; }
// The two sound names are what a large row is read for. The narrow menu label does not hold them down.
constexpr int nameMaximum (int width, int height) noexcept
{ return width >= 800 && height >= 56 ? 22 : maximumForWidth (width); }
inline constexpr int menuLabelLeft = 2, menuLabelRight = 14;
inline constexpr float frameInset = .75f;
inline constexpr float caretHalfWidth = 3.f, caretEdgeGap = 4.25f;

constexpr float caretCentre (int width) noexcept
{
    return float (width) - frameInset - caretEdgeGap - caretHalfWidth;
}

// Keep the picker instruction in an upper band, away from the APP-anchored
// list. At very short sizes preserve the room for the original wrapped text.
constexpr int pickerPromptHeight (int available, int heading) noexcept
{
    const auto band = 3 * heading + 8;
    return band < available ? band : available;
}

struct MenuRows { int y, height; };

constexpr MenuRows menuRows (int height, int text, int lines) noexcept
{
    const int fit = (height - 2) / lines;
    const int row = text + 2 < fit ? text + 2 : fit;
    return { (height - row * lines) / 2, row };
}

template <class Fits>
int largestSharedHeight (int width, Fits fits)
{
    for (int px = maximumForWidth (width); px >= minimumForWidth (width); --px)
        if (fits (px)) return px;
    return minimumForWidth (width);
}
}
