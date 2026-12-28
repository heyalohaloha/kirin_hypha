#pragma once

#include "HyphaSpectrumDeltaSelection.h"
#include "HyphaSpectrumGeometry.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

// Where the difference cannot be told (weak or missing bands), so the legend's note has a place.
namespace hypha::spectrum_painter
{
// Where a difference can be told: a value exists and both readings are clear of the display floor
// (the same judgement as the thin marks below). Lines are drawn only there.
inline spectrum_delta::Validity toldBands (const spectrum_delta::Bins& pre, const spectrum_delta::Bins& post,
                                           const spectrum_delta::Validity& valid, bool shape,
                                           const spectrum_delta::Validity& drawn)
{
    spectrum_delta::Validity told {};
    for (size_t index = 0; index < told.size(); ++index)
        told[index] = drawn[index] != 0u && kirin_hypha_spectrum_band_trust (
            pre[index], post[index], shape, valid[index] != 0u) == KIRIN_SPECTRUM_BAND_SUFFICIENT;
    return told;
}

inline bool anyBand (const spectrum_delta::Validity& valid)
{
    return std::any_of (valid.begin(), valid.end(), [] (uint8_t band) { return band != 0u; });
}

// No band can be told: one short line instead of a flat one.
inline void paintTooQuiet (juce::Graphics& g, juce::Rectangle<float> plot, presentation::Context presentation)
{
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (monoFont (presentation, typography::TextRole::status, typography::Composition::visualization));
    text_style::draw (g, "TOO QUIET TO COMPARE", plot.toNearestInt(), presentation,
                      typography::TextRole::status, juce::Justification::centred,
                      2, typography::Composition::visualization);
}

// The shaded ranges, a third of an octave or wider. Shading every single band beside a told one drew a
// row of thin stripes that moved with the music. A narrower break is shown by the break in the line itself.
inline std::vector<std::pair<size_t, size_t>> weakRanges (const std::array<bool, KIRIN_SPECTRUM_BAND_COUNT>& weak)
{
    static constexpr size_t reach = 6, narrowest = 8; // static: MSVC reads them inside the lambda below
    std::array<bool, KIRIN_SPECTRUM_BAND_COUNT> mostly {};
    for (size_t band = 0; band < weak.size(); ++band)
    {
        const size_t first = band > reach ? band - reach : 0, end = std::min (weak.size(), band + reach + 1);
        mostly[band] = 2 * (size_t) std::count (weak.begin() + (std::ptrdiff_t) first, weak.begin() + (std::ptrdiff_t) end, true) > end - first;
    }
    std::vector<std::pair<size_t, size_t>> ranges;
    for (size_t band = 0; band < mostly.size();)
    {
        if (! mostly[band]) { ++band; continue; }
        size_t end = band + 1;
        while (end < mostly.size() && mostly[end]) ++end;
        if (! ranges.empty() && band - ranges.back().second < narrowest) ranges.back().second = end;
        else ranges.emplace_back (band, end);
        band = end;
    }
    ranges.erase (std::remove_if (ranges.begin(), ranges.end(), [] (const auto& range) { return range.second - range.first < narrowest; }), ranges.end());
    return ranges;
}

template <typename Bins, typename Validity, typename Trust>
inline void paintWeakBands (juce::Graphics& g, juce::Rectangle<float> plot, const Bins& pre, const Bins& post,
                            const Validity& valid, Trust trust)
{
    const auto edge = [&plot] (size_t index) { // half way to the neighbouring band centres
        if (index == 0) return plot.getX();
        if (index >= KIRIN_SPECTRUM_BAND_COUNT) return plot.getRight();
        return juce::jmap (0.5f * (spectrum_geometry::bandCentreNormalisedX (index - 1)
                                   + spectrum_geometry::bandCentreNormalisedX (index)), plot.getX(), plot.getRight());
    };
    std::array<bool, KIRIN_SPECTRUM_BAND_COUNT> weak {};
    for (size_t band = 0; band < weak.size(); ++band) weak[band] = ! trust (pre[band], post[band], valid[band] != 0u);
    g.setColour (COL_TEXT_TERTIARY.withAlpha (0.11f));
    for (const auto& range : weakRanges (weak))
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (edge (range.first), plot.getY(), edge (range.second), plot.getBottom()));
}
}
