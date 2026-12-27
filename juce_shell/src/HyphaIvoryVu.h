#pragma once
#include "HyphaKeptArt.h"
#include "HyphaHybridVuPainter.h"
#include "HyphaTheme.h"
#include "HyphaTruePeakRail.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace hypha::hybrid_vu::ivory
{
inline constexpr float faceWidth = 300.0f, faceHeight = 190.0f;
inline constexpr std::array<juce::uint32, 4> paper { 0xfffff8e2, 0xfff6e8c4, 0xffe2cd98, 0xffab925c };
inline constexpr juce::uint32 ink = 0xff2a2114, softInk = 0xff4a3d27;
// A slightly brighter edge than #5c5246 preserves the 3:1 contrast against the dark recess.
inline constexpr juce::uint32 clipWell = 0xff100f0d, clipRim = 0xff706657;
inline const juce::Rectangle<float> window { 18.0f, 16.0f, 264.0f, 156.0f };

inline float vuNormalized (double vu) noexcept
{
    if (!std::isfinite (vu)) return 0.0f;
    constexpr double low = 0.1, high = 1.4125375446227544;
    return static_cast<float> ((std::pow (10.0, juce::jlimit (-20.0, 3.0, vu) / 20.0) - low) / (high - low));
}
inline float angleDegrees (float normalized) noexcept { return -44.0f + 88.0f * juce::jlimit (0.0f, 1.0f, normalized); }
inline juce::Point<float> radial (float degrees, float radius) noexcept
{
    const auto radians = degrees * (juce::MathConstants<float>::pi / 180.0f);
    return { 150.0f + radius * std::sin (radians), 206.0f - radius * std::cos (radians) };
}
inline juce::Rectangle<float> railFace (juce::Rectangle<int> bounds) noexcept
{
    const auto b = bounds.toFloat();
    return { b.getX() + b.getWidth() * 0.018f, b.getY() + b.getHeight() * 0.135f,
             b.getWidth() * 0.964f, b.getHeight() * 0.565f };
}
struct Plate
{
    juce::Rectangle<float> area;
    float scale() const noexcept { return area.getWidth() / faceWidth; }
    juce::Point<float> map (juce::Point<float> p) const noexcept { return area.getPosition() + p * scale(); }
    juce::Rectangle<float> map (juce::Rectangle<float> r) const noexcept
    {
        const auto p = map (r.getPosition());
        return { p.x, p.y, r.getWidth() * scale(), r.getHeight() * scale() };
    }
    bool compact() const noexcept { return area.getWidth() < 185.0f; }
    juce::AffineTransform transform() const noexcept
    { return juce::AffineTransform::scale (scale()).translated (area.getX(), area.getY()); }
};
inline float layoutScale (juce::Rectangle<int> bounds) noexcept { return bounds.getWidth() / 900.0f; }
inline juce::Rectangle<float> peakRow (juce::Rectangle<int> bounds) noexcept
{
    auto face = railFace (bounds);
    const auto minimum = bounds.getWidth() <= 300 ? 17.0f : bounds.getWidth() < 600 ? 24.0f : 0.0f;
    return face.removeFromBottom (juce::jmax (52.0f * layoutScale (bounds), minimum));
}
inline juce::Rectangle<float> peakHalf (juce::Rectangle<int> bounds, int channel) noexcept
{
    auto row = peakRow (bounds);
    const auto width = (row.getWidth() - 12.0f * layoutScale (bounds)) * 0.5f;
    return channel == 0 ? row.removeFromLeft (width) : row.removeFromRight (width);
}
inline juce::Point<float> peakPoint (juce::Rectangle<int> bounds, int channel, float amount) noexcept
{
    const auto half = peakHalf (bounds, channel);
    const auto k = layoutScale (bounds);
    const auto left = half.getX() + juce::jmax (40.0f * k, 16.0f);
    const auto right = half.getRight() - (bounds.getWidth() >= 600 ? juce::jmax (44.0f * k, 46.0f)
                                                                 : juce::jmax (28.0f * k, 20.0f));
    return { juce::jmap (amount, left, right),
             bounds.getWidth() <= 300 ? half.getCentreY() : half.getY() + 18.0f * k };
}
inline juce::Point<float> clipPoint (juce::Rectangle<int> bounds, int channel) noexcept
{
    return { peakHalf (bounds, channel).getRight() - 18.0f * layoutScale (bounds),
             peakPoint (bounds, channel, 1.0f).y };
}
inline juce::Font peakLabelFont (presentation::Context context)
{
    return minimumLabelFont (peak_rail::labelFontFor (context), 12.0f, true).withStyle (juce::Font::plain);
}
inline juce::Rectangle<float> clipNameArea (juce::Rectangle<int> bounds, int channel) noexcept
{
    const auto half = peakHalf (bounds, channel);
    constexpr float width = 36.0f;
    const auto right = juce::jmin (half.getRight(), clipPoint (bounds, channel).x + width * 0.5f);
    return { right - width, half.getBottom() - 12.0f - layoutScale (bounds), width, 12.0f };
}
inline std::vector<peak_rail::Label> peakLabels (juce::Rectangle<int> bounds, int channel,
                                                presentation::Context context)
{
    std::vector<peak_rail::Label> placed;
    if (bounds.getWidth() <= 300) return placed;
    const auto half = peakHalf (bounds, channel);
    const auto font = peakLabelFont (context);
    const auto k = layoutScale (bounds);
    const auto right = bounds.getWidth() >= 600 ? clipNameArea (bounds, channel).getX() - 1.0f
                                                 : half.getRight();
    const auto fit = half.withRight (right);
    const bool narrow = bounds.getWidth() <= 375;
    const auto priority = narrow ? std::array<int, 6> { 0, 3, -24, -18, -12, -6 }
                                 : std::array<int, 6> { 3, 0, -24, -18, -12, -6 };
    for (const auto value : priority)
    {
        if (narrow && value == 3) continue;
        const auto at = peakPoint (bounds, channel, truePeakNormalized (value));
        const juce::String text = value > 0 ? "+" + juce::String (value)
                               : value < 0 ? juce::String::charToString (0x2212) + juce::String (-value)
                                           : juce::String ("0");
        const auto width = std::ceil (tabularTextWidth (font, text)) + 2.0f;
        const juce::Rectangle<float> area (at.x - width * 0.5f, half.getBottom() - font.getHeight() - k,
                                           width, font.getHeight());
        bool free = fit.contains (area);
        for (const auto& other : placed) free = free && !other.area.expanded (2.0f, 0.0f).intersects (area);
        if (free) placed.push_back ({ text, area });
    }
    return placed;
}
inline juce::Rectangle<float> peakNameArea (juce::Rectangle<int> bounds, int channel) noexcept
{
    const auto half = peakHalf (bounds, channel);
    const auto start = peakPoint (bounds, channel, 0.0f);
    return { half.getX(), juce::jmax (half.getY(), start.y - 6.0f), start.x - half.getX() - 2.0f, 12.0f };
}
inline Plate plate (juce::Rectangle<int> bounds, int channel) noexcept
{
    auto face = railFace (bounds);
    const auto k = layoutScale (bounds);
    face.setBottom (peakRow (bounds).getY() - 6.0f * k);
    const auto gap = 12.0f * k;
    const auto width = juce::jmax (0.0f, juce::jmin ((face.getWidth() - gap) * 0.5f,
                                                  face.getHeight() * faceWidth / faceHeight));
    const auto height = width * faceHeight / faceWidth;
    return { { face.getCentreX() - width - gap * 0.5f + channel * (width + gap),
               face.getCentreY() - height * 0.5f, width, height } };
}
inline juce::Path arc (float from, float to, float radius)
{
    juce::Path p;
    for (int i = 0; i <= 64; ++i)
    {
        const auto at = radial (juce::jmap (i / 64.0f, from, to), radius);
        if (i == 0) p.startNewSubPath (at); else p.lineTo (at);
    }
    return p;
}
inline void setGradient (juce::Graphics& g, juce::uint32 a, juce::uint32 b, float bottom)
{
    g.setGradientFill ({ juce::Colour (a), 150.0f, 0.0f, juce::Colour (b), 150.0f, bottom, false });
}
inline std::uint32_t nextNoise (std::uint32_t& seed) noexcept
{
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return seed;
}
// Same deterministic artwork/colours, rasterised once at the rendering cap. No per-window
// noise allocations and no generated texture is stretched between independent meter values.
inline juce::Image brushedTexture()
{
    return kept_art::image (kept_art::Item::ivoryBrush, []
    {
        constexpr int resolution = 1;
        juce::Image image (juce::Image::ARGB, 1, static_cast<int> (faceHeight) * resolution, true);
        juce::Graphics layer (image);
        std::uint32_t seed = 0xad30428fu;
        for (int y = 1; y < static_cast<int> (faceHeight); ++y)
        {
            layer.setColour (((nextNoise (seed) & 1u) == 0 ? juce::Colours::white : juce::Colours::black).withAlpha (0.04f));
            layer.fillRect (0, y * resolution, 1, resolution);
        }
        return image;
    });
}

inline juce::Image grainTexture()
{
    return kept_art::image (kept_art::Item::ivoryGrain, []
    {
        juce::Image image (juce::Image::ARGB, 160, 160, true);
        juce::Graphics layer (image);
        std::uint32_t seed = 0x29ba713fu;
        for (int row = 0; row < 160; ++row)
            for (int column = 0; column < 160; ++column)
            {
                const auto n = nextNoise (seed);
                if ((n & 3u) != 0) continue;
                // The original 0.85 x 0.65 ellipse covered about a quarter of this cell.
                layer.setColour ((n & 4u) != 0 ? juce::Colours::white.withAlpha (0.01125f)
                                              : juce::Colour (0xff725b32).withAlpha (0.00875f));
                layer.fillRect (column, row, 1, 1);
            }
        return image;
    });
}
inline juce::Image paperGradientTexture()
{
    return kept_art::image (kept_art::Item::ivoryPaper, []
    {
        juce::Image image (juce::Image::ARGB, static_cast<int> (window.getWidth()),
                           static_cast<int> (window.getHeight()), true);
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::translation (-window.getX(), -window.getY()));
        juce::ColourGradient fill (juce::Colour (paper[0]), 150.0f, 178.0f,
                                    juce::Colour (paper[3]), 150.0f, -72.0f, true);
        fill.addColour (0.38, juce::Colour (paper[1])); fill.addColour (0.72, juce::Colour (paper[2]));
        g.setGradientFill (fill); g.fillRect (window);
        return image;
    });
}
enum class PaintPart { caseBody, windowBevel, paper, ticks, letters, mirror, reflection, dome, shadow, needle, field, values, count };
struct NoPaintProfile
{
    template <typename Draw>
    void operator() (PaintPart, Draw&& draw) const { draw(); }
};
template <typename Profile = NoPaintProfile>
inline void chassis (juce::Graphics& g, bool compact, Profile&& profile = {})
{
    const juce::Rectangle<float> outer { 0.0f, 0.0f, faceWidth, faceHeight };
    profile (PaintPart::caseBody, [&] {
        juce::ColourGradient metal (juce::Colour (0xff50575c), 150.0f, 0.0f,
                                   juce::Colour (0xff0f1214), 150.0f, faceHeight, false);
        metal.addColour (0.05, juce::Colour (0xff2c3236));
        metal.addColour (0.60, juce::Colour (0xff1a1e21));
        g.setGradientFill (metal); g.fillRoundedRectangle (outer, 15.0f);
        {
            const juce::Graphics::ScopedSaveState restore (g);
            juce::Path edge; edge.addRoundedRectangle (outer.reduced (1.0f), 14.0f);
            g.reduceClipRegion (edge);
            g.drawImage (brushedTexture(), outer, juce::RectanglePlacement::stretchToFit);
        }
        setGradient (g, 0xff626b71, 0xff101214, faceHeight);
        g.drawRoundedRectangle (outer.reduced (0.65f), 14.5f, 1.2f);
    });
    profile (PaintPart::windowBevel, [&] {
        juce::ColourGradient bevel (juce::Colour (0xff070808), 150.0f, 9.0f,
                                    juce::Colour (0xff6a7278), 150.0f, 179.0f, false);
        bevel.addColour (0.55, juce::Colour (0xff1d2124));
        g.setGradientFill (bevel); g.fillRoundedRectangle (window.expanded (7.0f), 15.0f);
        g.setColour (juce::Colour (0xff040505)); g.fillRoundedRectangle (window.expanded (1.5f), 10.5f);
    });
    if (!compact) profile (PaintPart::caseBody, [&] {
        for (const auto x : { 9.0f, 291.0f })
        {
            g.setGradientFill ({ juce::Colour (0xff9aa2a8), x, 91.0f, juce::Colour (0xff2a2f33), x, 99.0f, false });
            g.fillEllipse (x - 4.0f, 91.0f, 8.0f, 8.0f);
            g.setColour (juce::Colour (0xff15181a)); g.drawLine ({ x - 2.1f, 96.4f, x + 2.1f, 93.6f }, 0.9f);
        }
    });
}
inline void paperInset (juce::Graphics& g)
{
    g.drawImage (paperGradientTexture(), window, juce::RectanglePlacement::stretchToFit);
    const auto tile = juce::AffineTransform::scale (window.getWidth() / 160.0f, window.getHeight() / 160.0f)
        .translated (window.getX(), window.getY());
    g.setFillType (juce::FillType (grainTexture(), tile)); g.fillRect (window);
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
template <typename Profile = NoPaintProfile>
inline void graduations (juce::Graphics& g, bool compact, Profile&& profile = {})
{
    if (!compact) profile (PaintPart::mirror, [&] {
        const auto mirror = arc (-44.0f, 44.0f, 135.0f);
        g.setColour (juce::Colour (0xff3b3326)); g.strokePath (mirror, juce::PathStrokeType (4.2f));
        juce::ColourGradient silver (juce::Colour (0xff9aa1a6), 56.0f, 100.0f,
                                     juce::Colour (0xff8e959a), 244.0f, 100.0f, false);
        silver.addColour (0.19, juce::Colour (0xffeef1f3)); silver.addColour (0.48, juce::Colour (0xffa7aeb3));
        silver.addColour (0.72, juce::Colour (0xfff4f6f7)); g.setGradientFill (silver);
        g.strokePath (mirror, juce::PathStrokeType (3.0f));
    });
    profile (PaintPart::ticks, [&] {
        const auto zero = angleDegrees (vuNormalized (0.0));
        g.setColour (juce::Colour (ink));
        g.strokePath (arc (-44.0f, zero, 149.0f), juce::PathStrokeType (1.54f));
        g.setGradientFill ({ juce::Colour (0xff8a6a2e), 150.0f, 46.0f,
                             juce::Colour (0xff6f5320), 250.0f, 96.0f, false });
        g.strokePath (arc (zero, 44.0f, 153.0f), juce::PathStrokeType (6.0f));
        for (const auto value : { -20, -10, -9, -8, -7, -6, -5, -4, -3, -2, -1, 0, 1, 2, 3 })
        {
            const bool shortTick = value == -9 || value == -8 || value == -6 || value == -4;
            const auto degrees = angleDegrees (vuNormalized (value));
            g.setColour (juce::Colour (shortTick ? softInk : value > 0 ? 0xff6f5320 : ink));
            g.drawLine ({ radial (degrees, 149.0f), radial (degrees, shortTick ? 155.0f : 161.0f) },
                        shortTick ? 0.8f : value == 0 ? 2.0f : 1.3f);
        }
    });
}
inline juce::Image plateBody (bool compact)
{
    const auto render = [] (bool narrowFace)
    {
        constexpr float rasterScale = 2.0f;
        juce::Image image (juce::Image::ARGB, juce::roundToInt (faceWidth * rasterScale),
                          juce::roundToInt (faceHeight * rasterScale), true);
        juce::Graphics layer (image);
        layer.addTransform (juce::AffineTransform::scale (rasterScale));
        chassis (layer, narrowFace);
        juce::Path clip; clip.addRoundedRectangle (window, 9.0f);
        layer.reduceClipRegion (clip);
        paperInset (layer);
        return image;
    };
    return kept_art::image (compact ? kept_art::Item::ivoryCompactPlate : kept_art::Item::ivoryPlate,
                            [&] { return render (compact); });
}
template <typename Profile = NoPaintProfile>
inline void paintPlate (juce::Graphics& g, Plate face, Profile&& profile = {})
{
    if (face.area.isEmpty()) return;
    const juce::Graphics::ScopedSaveState restore (g);
    // Screws and corner bevels are high-contrast contours, not flat textures.
    // Draw their paths on the output pixel grid; retain the reusable paper and brush textures.
    g.addTransform (face.transform());
    chassis (g, face.compact(), profile);
    juce::Path clip; clip.addRoundedRectangle (window, 9.0f); g.reduceClipRegion (clip);
    profile (PaintPart::paper, [&] { paperInset (g); });
    graduations (g, face.compact(), profile);
}
inline void paintReflection (juce::Graphics& g, Plate face)
{
    if (face.area.isEmpty()) return;
    const juce::Graphics::ScopedSaveState restore (g);
    g.addTransform (face.transform());
    juce::Path clip; clip.addRoundedRectangle (window, 9.0f); g.reduceClipRegion (clip);
    g.setGradientFill ({ juce::Colours::white.withAlpha (0.30f), 21.0f, 18.0f,
                         juce::Colours::white.withAlpha (0.0f), 175.0f, 100.0f, false });
    juce::Path sheen; sheen.startNewSubPath (18.0f, 16.0f); sheen.lineTo (282.0f, 16.0f);
    sheen.quadraticTo (180.0f, 45.0f, 18.0f, 105.0f); sheen.closeSubPath(); g.fillPath (sheen);
    g.setColour (juce::Colours::white.withAlpha (0.22f));
    g.drawLine ({ 25.0f, 19.0f, 272.0f, 19.0f }, 0.8f);
}
struct Label
{
    juce::String text;
    juce::Rectangle<float> area;
    juce::Font font;
    juce::Colour colour;
};
inline juce::String number (int value)
{
    // The existing Latin face owns both signs/digits; U+2212 took the whole label to the CJK fallback.
    return juce::String (value);
}
inline std::vector<Label> labels (Plate face, const State& state, int channel)
{
    std::vector<Label> result;
    if (face.area.isEmpty()) return result;
    const auto captionArea = face.map (window.reduced (4.0f, 2.0f));
    const auto scale = face.scale();
    const auto add = [&] (juce::String text, juce::Point<float> logical, float size, bool strong,
                         bool volumeUnits = false, bool numeric = false)
    {
        constexpr auto role = typography::TextRole::axis;
        constexpr auto kind = typography::Composition::instrument;
        auto font = volumeUnits ? monoFont (state.presentation, role, kind) : labelFont (state.presentation, role, kind);
        font = minimumLabelFont (font, juce::jmax (12.0f, size * scale), true);
        if (!numeric && requiresNativeTextFont (text)) font = nativeTextFontLike (font);
        font = font.withStyle (strong || numeric ? juce::Font::bold : juce::Font::plain);
        const auto width = std::ceil (font.getStringWidthFloat (text)) + 2.0f;
        const auto at = face.map (logical);
        if (width > captionArea.getWidth()) return;
        const auto left = juce::jlimit (captionArea.getX(), captionArea.getRight() - width, at.x - width * 0.5f);
        const juce::Rectangle<float> area (left, at.y - font.getHeight() * 0.5f, width, font.getHeight());
        if (!captionArea.contains (area)) return;
        for (const auto& other : result)
            if (other.area.expanded (1.0f).intersects (area)) return;
        const auto colour = juce::Colour (ink);
        result.push_back ({ text, area, font, volumeUnits ? colour.interpolatedWith (juce::Colour (paper[1]), 0.30f) : colour });
    };
    add (channel == 0 ? (state.meter.channels == 1 ? "MONO" : "L") : state.meter.channels > 1 ? "R" : hypha::emDash(), { 43.0f, 153.0f }, 14.0f, true);
    const auto calibration = vu_calibration::valid (state.calibrationDbfs)
                               ? state.calibrationDbfs : vu_calibration::defaultDbfs;
    const bool withVolumeUnits = face.area.getWidth() >= 300.0f;
    add ("VU", { 150.0f, withVolumeUnits ? 117.0f : 127.0f }, 26.0f, false);
    // At the two smallest sizes the retained footer still gives the calibration.
    if (!face.compact()) add ("0 VU=" + number (calibration), { 225.0f, withVolumeUnits ? 158.0f : 155.0f },
                              13.0f, false, false, true);
    if (withVolumeUnits) add ("VOLUME UNITS", { 150.0f, 141.0f }, 13.0f, false, true);
    // Keep endpoints, zero and the broad steps before filling narrower subdivisions.
    for (const auto value : { -20, 3, 0, -10, -5, -7, -3, -2, -1, 1, 2 })
    {
        if (face.area.getWidth() < 200.0f && (value == -20 || value == 3)) continue;
        if (face.compact() && value != -10 && value != -5 && value != 0) continue;
        const auto title = (value > 0 ? "+" : "") + number (value);
        add (title, radial (angleDegrees (vuNormalized (value)), 171.0f),
             value == 0 ? 16.0f : 14.0f, false, false, true);
    }
    return result;
}
inline void paintCaptions (juce::Graphics& g, Plate face, const State& state, int channel)
{
    for (const auto& item : labels (face, state, channel))
    {
        g.setColour (item.colour); g.setFont (minimumLabelFont (item.font, item.font.getHeight()));
        text_style::drawText (g, item.text, item.area, juce::Justification::centred, false, text_style::LabelPolicy::fixed);
    }
}
inline juce::Line<float> needleLine (float normalized) noexcept
{
    const auto degrees = angleDegrees (normalized);
    return { radial (degrees, 44.0f), radial (degrees, 158.0f) };
}
inline juce::Rectangle<float> domeBounds() noexcept { return { 116.0f, 154.0f, 68.0f, 18.0f }; }
template <typename Profile = NoPaintProfile>
inline void paintNeedle (juce::Graphics& g, Plate face, float normalized, bool show, Profile&& profile = {}, bool rightVu = false)
{
    if (face.area.isEmpty() || !show) return;
    const juce::Graphics::ScopedSaveState restore (g);
    g.addTransform (face.transform());
    // The swept needle and displaced shadow stay clear of the rounded corners.
    g.reduceClipRegion (window.getSmallestIntegerContainer());
    {
        const auto line = needleLine (normalized);
        profile (PaintPart::shadow, [&] {
            const juce::Line<float> shadow (line.getStart() + juce::Point<float> (4.0f, 3.0f),
                                           line.getEnd() + juce::Point<float> (4.0f, 3.0f));
            g.setColour (juce::Colour (40, 26, 6).withAlpha (0.15f)); g.drawLine (shadow, 4.0f);
            g.setColour (juce::Colour (40, 26, 6).withAlpha (0.31f)); g.drawLine (shadow, 2.0f);
        });
        profile (PaintPart::needle, [&] {
            const auto normal = (line.getEnd() - line.getStart()) / line.getLength();
            const juce::Point<float> tangent (-normal.y, normal.x);
            juce::Path needle;
            needle.startNewSubPath (line.getStart() + tangent * 1.154f);
            needle.lineTo (line.getEnd() + tangent * 0.577f);
            needle.lineTo (line.getEnd() - tangent * 0.577f);
            needle.lineTo (line.getStart() - tangent * 1.154f);
            needle.closeSubPath();
            g.setColour (rightVu ? juce::Colour (0xff50575c) : juce::Colour (ink));
            g.fillPath (needle);
            if (rightVu) { g.setColour (juce::Colour (ink)); g.strokePath (needle, juce::PathStrokeType (0.65f)); }
        });
    }
}
inline void paintDome (juce::Graphics& g, Plate face)
{
    if (face.area.isEmpty()) return;
    const juce::Graphics::ScopedSaveState restore (g);
    g.addTransform (face.transform());
    // The 34×22 values are radii. The lower window edge crops the dome.
    juce::Path crop; crop.addRoundedRectangle (window, 9.0f); g.reduceClipRegion (crop);
    juce::ColourGradient shine (juce::Colour (0xff5b5f63), 140.0f, 150.0f,
                                juce::Colour (0xff050606), 140.0f, 190.0f, true);
    shine.addColour (0.25, juce::Colour (0xff202326));
    g.setGradientFill (shine); g.fillEllipse (116.0f, 154.0f, 68.0f, 44.0f);
    {
        const juce::Graphics::ScopedSaveState keep (g);
        juce::Path glass; glass.addEllipse (116.0f, 154.0f, 68.0f, 44.0f); g.reduceClipRegion (glass);
        const auto glint = juce::Colour (0xffd1d2ce);
        g.setGradientFill ({ glint.withAlpha (0.35f), 139.0f, 160.0f,
                             glint.withAlpha (0.0f), 150.0f, 168.0f, true });
        g.fillEllipse (120.5f, 154.0f, 36.0f, 17.0f);
    }
    juce::Path rim; rim.startNewSubPath (119.0f, 169.5f);
    rim.cubicTo (122.5f, 161.0f, 132.0f, 155.8f, 147.5f, 154.8f);
    g.setColour (juce::Colour (255, 250, 238).withAlpha (0.22f));
    g.strokePath (rim, juce::PathStrokeType (0.85f));
}
inline juce::RectangleList<int> dirtyRegions (juce::Rectangle<int> bounds, int channel, float before, float after)
{
    juce::RectangleList<int> result;
    const auto face = plate (bounds, channel);
    if (face.area.isEmpty()) return result;
    for (const auto at : { before, after })
    {
        const auto line = needleLine (at);
        // Cover both endpoints' actual lines plus 4×3 shadow, stroke and antialiasing.
        for (int section = 0; section < 5; ++section)
        {
            const auto a = face.map (line.getPointAlongLineProportionally (section / 5.0f));
            const auto b = face.map (line.getPointAlongLineProportionally ((section + 1) / 5.0f));
            result.add (juce::Rectangle<float> (std::min (a.x, b.x), std::min (a.y, b.y),
                                                std::abs (a.x - b.x), std::abs (a.y - b.y))
                            .expanded (8.0f * face.scale() + 2.0f).getSmallestIntegerContainer().getIntersection (bounds));
        }
    }
    result.add (face.map (domeBounds()).expanded (2.0f).getSmallestIntegerContainer().getIntersection (bounds));
    return result;
}
}
