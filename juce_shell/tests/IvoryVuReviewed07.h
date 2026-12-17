#pragma once
#include "../src/HyphaIvoryVu.h"
#include "../src/HyphaJungleMaterial.h"
#include <BinaryData.h>

// Synthetic visual oracle for the selected S1 artwork, copied from exact immutable #07
// da0db0ed1be6cc3647ee1d2a5ff490bad78d63b7. Foreground and all scale geometry are unchanged
// between snapshots, so only the frozen static field and plate bodies need duplication.
namespace hypha::hybrid_vu::ivory_reviewed_07
{
using ivory::faceWidth;
using ivory::faceHeight;
using ivory::window;
using ivory::paper;
using ivory::Plate;
using ivory::setGradient;
inline std::uint32_t nextNoise (std::uint32_t& seed) noexcept
{
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return seed;
}
inline void chassis (juce::Graphics& g, bool compact)
{
    const juce::Rectangle<float> outer { 0.0f, 0.0f, faceWidth, faceHeight };
    juce::ColourGradient metal (juce::Colour (0xff50575c), 150.0f, 0.0f,
                               juce::Colour (0xff0f1214), 150.0f, faceHeight, false);
    metal.addColour (0.05, juce::Colour (0xff2c3236));
    metal.addColour (0.60, juce::Colour (0xff1a1e21));
    g.setGradientFill (metal); g.fillRoundedRectangle (outer, 15.0f);
    {
        const juce::Graphics::ScopedSaveState restore (g);
        juce::Path edge; edge.addRoundedRectangle (outer.reduced (1.0f), 14.0f);
        g.reduceClipRegion (edge);
        std::uint32_t seed = 0xad30428fu;
        juce::Path light, dark;
        for (int y = 1; y < 190; ++y)
            ((nextNoise (seed) & 1u) == 0 ? light : dark).addRectangle (0.0f, static_cast<float> (y), 300.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.04f)); g.fillPath (light);
        g.setColour (juce::Colours::black.withAlpha (0.04f)); g.fillPath (dark);
    }
    setGradient (g, 0xff626b71, 0xff101214, faceHeight);
    g.drawRoundedRectangle (outer.reduced (0.65f), 14.5f, 1.2f);
    juce::ColourGradient bevel (juce::Colour (0xff070808), 150.0f, 9.0f,
                                juce::Colour (0xff6a7278), 150.0f, 179.0f, false);
    bevel.addColour (0.55, juce::Colour (0xff1d2124));
    g.setGradientFill (bevel); g.fillRoundedRectangle (window.expanded (7.0f), 15.0f);
    g.setColour (juce::Colour (0xff040505)); g.fillRoundedRectangle (window.expanded (1.5f), 10.5f);
    if (!compact)
        for (const auto x : { 9.0f, 291.0f })
        {
            g.setGradientFill ({ juce::Colour (0xff9aa2a8), x, 91.0f, juce::Colour (0xff2a2f33), x, 99.0f, false });
            g.fillEllipse (x - 4.0f, 91.0f, 8.0f, 8.0f);
            g.setColour (juce::Colour (0xff15181a)); g.drawLine ({ x - 2.1f, 96.4f, x + 2.1f, 93.6f }, 0.9f);
        }
}
inline void paperInset (juce::Graphics& g)
{
    juce::ColourGradient fill (juce::Colour (paper[0]), 150.0f, 178.0f,
                               juce::Colour (paper[3]), 150.0f, -72.0f, true);
    fill.addColour (0.38, juce::Colour (paper[1])); fill.addColour (0.72, juce::Colour (paper[2]));
    g.setGradientFill (fill); g.fillRect (window);
    std::uint32_t seed = 0x29ba713fu;
    juce::Path light, dark;
    for (int row = 0; row < 160; ++row)
        for (int column = 0; column < 160; ++column)
        {
            const auto n = nextNoise (seed);
            if ((n & 3u) != 0) continue;
            auto& path = (n & 4u) != 0 ? light : dark;
            path.addEllipse (window.getX() + column * window.getWidth() / 160.0f,
                             window.getY() + row * window.getHeight() / 160.0f, 0.85f, 0.65f);
        }
    g.setColour (juce::Colour (0xff725b32).withAlpha (0.035f)); g.fillPath (dark);
    g.setColour (juce::Colours::white.withAlpha (0.045f)); g.fillPath (light);
    const juce::Colour topShadow (46, 30, 8);
    g.setGradientFill ({ topShadow.withAlpha (0.50f), 150.0f, 16.0f, topShadow.withAlpha (0.0f), 150.0f, 46.0f, false });
    g.fillRect (window.withHeight (30.0f));
    for (const bool left : { true, false })
    {
        const auto x = left ? 18.0f : 282.0f;
        g.setGradientFill ({ topShadow.withAlpha (0.32f), x, 94.0f,
                             topShadow.withAlpha (0.0f), x + (left ? 22.0f : -22.0f), 94.0f, false });
        g.fillRect (left ? window.withWidth (22.0f) : window.withX (260.0f).withWidth (22.0f));
    }
}
inline void paintPlate (juce::Graphics& g, Plate face)
{
    if (face.area.isEmpty()) return;
    const juce::Graphics::ScopedSaveState restore (g);
    g.addTransform (face.transform());
    chassis (g, face.compact());
    juce::Path clip; clip.addRoundedRectangle (window, 9.0f); g.reduceClipRegion (clip);
    paperInset (g);
    ivory::graduations (g, face.compact());
}
void paintIvoryField (juce::Graphics& g, juce::Rectangle<int> bounds, const juce::Image& chassis)
{
    const auto k = ivory::layoutScale (bounds);
    // Round outwards so the old frame cannot leak through at fractional editor scales.
    const juce::Rectangle<float> dark (bounds.getX() + 13.0f * k, bounds.getY() + 78.0f * k,
                                       874.0f * k, 342.0f * k);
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


inline void paintStatic (juce::Graphics& g, juce::Rectangle<int> bounds, const State& state)
{
    static const auto chassis = juce::ImageFileFormat::loadFrom (BinaryData::hybrid_vu_chassis_png,
                            static_cast<std::size_t> (BinaryData::hybrid_vu_chassis_pngSize));
    if (chassis.isValid()) g.drawImage (chassis, bounds.toFloat(), juce::RectanglePlacement::stretchToFit);
    else { g.setColour (BG.darker (0.38f)); g.fillRect (bounds); }
    if (state.jungle) jungle_material::paintVuAcceleration (g, bounds.toFloat(), state.role);
    paintIvoryField (g, bounds, chassis);
    for (int channel = 0; channel < 2; ++channel)
        ivory_reviewed_07::paintPlate (g, ivory::plate (bounds, channel));
}
}
