#pragma once
#include <cmath>
#include <optional>

namespace hypha::measure_face
{
// Presentation-only. The source is the current, uniquely looked-up observed
// point. Do not give history, spread, an unproved point, or a plan a new label.
inline std::optional<double> autoGainCardFrequency (bool complete, bool acceptedPoint, unsigned recipe,
                                                   bool varying, double hz, double sampleRate) noexcept
{
    if (! complete || ! acceptedPoint || recipe != 11 || varying
        || ! std::isfinite (hz) || ! std::isfinite (sampleRate)
        || hz <= 0. || sampleRate <= 0. || hz >= sampleRate * 0.5)
        return {};
    return hz;
}

inline bool autoGainCardDetailFits (int height, float slotWidth, float titleWidth,
                                    float valueWidth, float frequencyWidth) noexcept
{
    // Widths are actual displayed-glyph advances at the existing 12 px floor.
    return height >= 45 && slotWidth > 0.f && titleWidth > 0.f && valueWidth > 0.f
        && frequencyWidth > 0.f && titleWidth <= slotWidth && valueWidth <= slotWidth
        && frequencyWidth <= slotWidth;
}
}
