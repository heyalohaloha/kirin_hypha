#include "HyphaIvoryVuPainter.h"
#include "HyphaIvoryVu.h"
#include "HyphaIvoryVuUnit.h"
#include "HyphaKeptArt.h"
#include "HyphaFractionalRaster.h"
#include "HyphaTruePeakRail.h"
#include "HyphaTheme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace hypha::hybrid_vu
{
namespace ivory_painter
{
namespace
{
float scaled (float value, float width, float minimum) noexcept
{
    return juce::jmax (minimum, value * width / 900.0f);
}
}

juce::Rectangle<float> ivoryFieldBounds (juce::Rectangle<int> bounds)
{
    const auto k = ivory::layoutScale (bounds);
    return { bounds.getX() + 13.0f * k, bounds.getY() + 78.0f * k, 874.0f * k, 342.0f * k };
}

void makeIvoryField (juce::Graphics& g, juce::Rectangle<int> bounds, const juce::Image& chassis)
{
    // Round outwards so the old frame cannot leak through at fractional editor scales.
    const auto dark = ivoryFieldBounds (bounds);
    juce::Graphics::ScopedSaveState restore (g);
    g.reduceClipRegion (dark.getSmallestIntegerContainer());
    g.setColour (BG); g.fillRect (dark.getSmallestIntegerContainer());
    if (chassis.isValid())
    {
        const auto sx = chassis.getWidth() / 900.0f;
        const auto sy = chassis.getHeight() / 600.0f;
        const auto tile = chassis.getClippedImage (juce::Rectangle<float> (570.0f * sx, 18.0f * sy,
                          290.0f * sx, 52.0f * sy).getSmallestIntegerContainer());
        if (tile.isValid())
        {
            const auto tw = dark.getWidth() / 3.0f;
            const auto th = dark.getHeight() / 6.0f;
            for (int y = 0; y < 6; ++y)
            for (int x = 0; x < 3; ++x)
            {
                const auto rx = (x % 2) != 0, ry = (y % 2) != 0;
                const auto transform = juce::AffineTransform::scale ((rx ? -tw : tw) / tile.getWidth(),
                                                                      (ry ? -th : th) / tile.getHeight())
                    .translated (dark.getX() + (x + int (rx)) * tw, dark.getY() + (y + int (ry)) * th);
                g.drawImageTransformed (tile, transform);
            }
        }
    }
    const auto tint = juce::Colour (0xff28241f);
    g.setGradientFill ({ tint.withAlpha (0.10f), dark.getCentreX(), dark.getCentreY(),
                         tint.withAlpha (0.0f), dark.getCentreX() + dark.getWidth() * 0.48f,
                         dark.getCentreY(), true });
    g.fillEllipse (dark.reduced (dark.getWidth() * 0.02f, dark.getHeight() * 0.035f));
}

// Cache only immutable static artwork, at its actual output scale. The
// per-window layer cache still owns meter readings, needles and invalidation.
struct IvoryArtwork
{
    struct Entry
    {
        juce::Point<int> size;
        juce::Rectangle<int> pixels;
        float scale = 0.0f;
        juce::Image artwork;
        unsigned age = 0;
    };
    std::array<Entry, 2> entries;
    unsigned tick = 0;
};

template <typename Draw>
void paintIvoryStaticArtwork (juce::Graphics& g, juce::Rectangle<int> bounds,
                              juce::Rectangle<int> crop, kept_art::Item item, Draw&& draw)
{
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (bounds.getX() != 0 || bounds.getY() != 0 || ! std::isfinite (scale) || scale < 1.0f || scale > 4.0f)
    {
        draw (g);
        return;
    }
    const auto pixels = crop.toFloat().transformedBy (juce::AffineTransform::scale (scale)).getSmallestIntegerContainer();
    constexpr std::int64_t pixelLimit = 3'000'000;
    if (pixels.isEmpty() || std::int64_t (pixels.getWidth()) * pixels.getHeight() > pixelLimit)
    {
        draw (g);
        return;
    }
    juce::Image artwork;
    {
        const auto kept = kept_art::memo<IvoryArtwork> (item);
        auto& cache = kept->entries;
        using Entry = IvoryArtwork::Entry;
        const juce::Point<int> size { bounds.getWidth(), bounds.getHeight() };
        const auto match = std::find_if (cache.begin(), cache.end(), [&] (const Entry& entry) {
            return entry.artwork.isValid() && entry.size == size && entry.scale == scale && entry.pixels == pixels;
        });
        auto& entry = match != cache.end() ? *match
            : *std::min_element (cache.begin(), cache.end(), [] (const Entry& x, const Entry& y) { return x.age < y.age; });
        if (match == cache.end())
        {
            juce::Image native (juce::Image::ARGB, pixels.getWidth(), pixels.getHeight(), true);
            juce::Graphics raster (native);
            raster.addTransform (juce::AffineTransform::scale (scale)
                .translated (static_cast<float> (-pixels.getX()), static_cast<float> (-pixels.getY())));
            draw (raster);
            entry.size = size; entry.scale = scale; entry.pixels = pixels; entry.artwork = native;
        }
        entry.age = ++kept->tick;
        artwork = entry.artwork;
    }
    g.drawImageTransformed (artwork, juce::AffineTransform::scale (1.0f / scale)
        .translated (pixels.getX() / scale, pixels.getY() / scale));
}

void paintIvoryField (juce::Graphics& g, juce::Rectangle<int> bounds, const juce::Image& chassis)
{
    paintIvoryStaticArtwork (g, bounds, ivoryFieldBounds (bounds).getSmallestIntegerContainer(),
                             kept_art::Item::ivoryField, [&] (juce::Graphics& target) { makeIvoryField (target, bounds, chassis); });
}

void paintIvoryPlatePair (juce::Graphics& g, juce::Rectangle<int> bounds)
{
    const auto left = ivory::plate (bounds, 0), right = ivory::plate (bounds, 1);
    const auto crop = left.area.getUnion (right.area).expanded (2.0f).getSmallestIntegerContainer();
    paintIvoryStaticArtwork (g, bounds, crop, kept_art::Item::ivoryDials, [&] (juce::Graphics& target) {
        ivory::paintPlate (target, left);
        ivory::paintPlate (target, right);
    });
}

void paintIvoryRailLabels (juce::Graphics& g, juce::Rectangle<int> bounds, const State& state)
{
    const auto font = ivory::peakLabelFont (state.presentation);
    for (int channel = 0; channel < 2; ++channel)
    {
        if (channel == 1 && state.meter.channels < 2) continue;
        const auto area = ivory::peakNameArea (bounds, channel);
        const juce::String full = state.meter.channels == 1 ? "TP" : channel == 0 ? "TP L" : "TP R";
        const juce::String shortName = state.meter.channels == 1 ? "TP" : channel == 0 ? "L" : "R";
        g.setColour (COL_NORMAL);
        drawTabularText (g, font, tabularTextWidth (font, full) <= area.getWidth() ? full : shortName,
                         area, juce::Justification::centredLeft);
        for (const auto& label : ivory::peakLabels (bounds, channel, state.presentation))
            drawTabularText (g, font, label.text, label.area, juce::Justification::centred);
        if (const auto unit = ivory::peakUnitArea (bounds, channel, state.presentation); ! unit.isEmpty())
            drawTabularText (g, font, "dBTP", unit, juce::Justification::centredLeft);
        if (bounds.getWidth() >= 600)
            drawTabularText (g, font, "CLIP", ivory::clipNameArea (bounds, channel), juce::Justification::centred);
    }
}

void paintIvoryRails (juce::Graphics& g, juce::Rectangle<int> bounds, const State& state)
{
    const auto face = ivory::railFace (bounds);
    const auto inner = face.reduced (scaled (12.0f, face.getWidth(), 3.0f));
    const auto compact = face.getWidth() < 410.0f;
    const auto radius = juce::jmax (7.0f * ivory::layoutScale (bounds), 3.0f);
    for (int channel = 0; channel < 2; ++channel)
    {
        const juce::Graphics::ScopedSaveState restore (g);
        g.reduceClipRegion (ivory::peakHalf (bounds, channel).getSmallestIntegerContainer());
        const auto first = ivory::peakPoint (bounds, channel, 0.0f);
        const auto last = ivory::peakPoint (bounds, channel, 1.0f);
        peak_rail::paintSegments (g, inner, state, channel, compact,
            [=] (float amount) { return juce::Point<float> { juce::jmap (amount, first.x, last.x), first.y }; });
        const auto at = ivory::clipPoint (bounds, channel);
        const juce::Rectangle<float> halo (at.x - radius, at.y - radius, radius * 2.0f, radius * 2.0f);
        const auto on = state.cumulativeAvailable && channel < state.meter.channels
                     && state.meter.channel_clip_latched[channel] != 0;
        g.setColour (juce::Colour (ivory::clipWell)); g.fillEllipse (halo);
        g.setColour (juce::Colour (ivory::clipRim)); g.drawEllipse (halo.reduced (0.5f), 1.0f);
        if (on)
        {
            g.setColour (COL_FLORA_BR.withAlpha (0.16f)); g.fillEllipse (halo);
            g.setColour (COL_FLORA_BR.withAlpha (0.96f)); g.fillEllipse (halo.reduced (radius * 0.60f));
        }
    }
}

void paintDialLayer (juce::Graphics& g, juce::Rectangle<int> bounds, const State& state, bool captions)
{
    if (! captions)
    {
        paintIvoryPlatePair (g, bounds);
        return;
    }
    paintIvoryRailLabels (g, bounds, state);
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto plate = ivory::plate (bounds, channel);
        ivory::paintReflection (g, plate);
        ivory::paintDome (g, plate);
        ivory::paintCaptions (g, plate, state, channel);
    }
}

void paint (juce::Graphics& g, juce::Rectangle<int> bounds, const State& state)
{
    paintVuStatic (g, bounds, state);
    ivory_painter::paintDialLayer (g, bounds, state, false);
    // The separate bottom rail keeps the dial and peak/CLIP chrome from competing.
    paintVuDynamic (g, bounds, state);
    const auto position = [&] (int channel)
    {
        const auto db = state.currentAvailable && channel < state.meter.channels ? state.meter.channel_vu_dbfs[channel]
                                                                                 : std::numeric_limits<double>::quiet_NaN();
        return needleNormalized (db, state.calibrationDbfs, state.material);
    };
    paintNeedles (g, bounds, state, position (0), position (1));
    // Same explicit transparency group and order as the retained layer: paper, needle/shadow,
    // window reflection/light, then dome. Direct rendering independently builds its own overlay.
    if (bounds.isEmpty()) return;
    const auto scale = fractional_raster::scaleFor (g.getInternalContext().getPhysicalPixelScaleFactor());
    const juce::Rectangle<int> local (0, 0, bounds.getWidth(), bounds.getHeight());
    juce::Image overlay (juce::Image::ARGB, fractional_raster::coveringExtent (local.getWidth(), scale),
                         fractional_raster::coveringExtent (local.getHeight(), scale), true);
    {
        juce::Graphics layer (overlay);
        layer.addTransform (juce::AffineTransform::scale (scale));
        ivory_painter::paintDialLayer (layer, local, state, true);
    }
    const juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (bounds);
    g.drawImageTransformed (overlay, juce::AffineTransform::scale (1.0f / scale)
                                .translated (static_cast<float> (bounds.getX()), static_cast<float> (bounds.getY())));
}
}

void paintIvoryPeakLabels (juce::Graphics& g, juce::Rectangle<int> bounds, const State& state)
{ ivory_painter::paintIvoryRailLabels (g, bounds, state); }
}
