#pragma once
#include "HyphaIvoryVu.h"
#include "HyphaTextStyle.h"

namespace hypha::hybrid_vu::ivory_alt
{
inline constexpr int dialCount (observatory::Role role) noexcept
{ return role == observatory::Role::pre ? 1 : 2; }

// Choose the actual Japanese weight, not a synthetic style on a face that
// can fall back to regular Japanese glyphs. Use the same font to fit and paint.
inline juce::Font songNameFont (const juce::Font& font, const juce::String& text)
{
    return requiresNativeTextFont (text) ? ivorySongFontLike (font) : font;
}

inline juce::Font noticeFont (const juce::Font& font, const juce::String& text)
{
    return requiresNativeTextFont (text) ? ivoryNoticeFontLike (font) : font;
}

struct Layout
{
    juce::Rectangle<float> footer, sideLeft, sideRight;
    std::array<ivory::Plate, 2> plates;
    int count = 0;
};
inline Layout layout (juce::Rectangle<int> bounds, observatory::Role role, float rowHeight = 12.0f)
{
    Layout result;
    result.count = dialCount (role);
    auto face = ivory::railFace (bounds);
    const auto gap = 12.0f * ivory::layoutScale (bounds);
    face.setBottom (ivory::peakRow (bounds).getY() - gap * 0.5f);
    const bool sides = role == observatory::Role::pre && bounds.getWidth() >= 450;
    result.footer = face.removeFromBottom (sides ? 0.0f : rowHeight);
    face.removeFromBottom (2.0f);
    const auto width = juce::jmax (0.0f,
        juce::jmin ((face.getWidth() - (result.count - 1) * gap) / result.count,
                     face.getHeight() * ivory::faceWidth / ivory::faceHeight));
    const auto height = juce::jmin (face.getHeight(), width * ivory::faceHeight / ivory::faceWidth);
    // Add the remaining inset to the exact origin: centre-minus-half can round outside a full-height face.
    const auto occupied = result.count * width + (result.count - 1) * gap;
    const auto left = face.getX() + 0.5f * juce::jmax (0.0f, face.getWidth() - occupied);
    const auto top = face.getY() + 0.5f * (face.getHeight() - height);
    for (int c = 0; c < result.count; ++c)
        result.plates[static_cast<size_t> (c)].area = { left + c * (width + gap), top, width, height };
    if (sides)
    {
        result.sideLeft = face.withRight (left - 3.0f);
        result.sideRight = face.withLeft (left + width + 3.0f);
    }
    return result;
}

inline constexpr juce::uint32 companionPre = 0xff265d60, companionRef = 0xff6f5320;
inline bool isSmall (juce::Rectangle<int> bounds) noexcept { return bounds.getWidth() < 450; }

inline juce::String luDeltaLabel (const juce::String& window, const juce::String& value)
{ return window + " POST - PRE " + value + " LU"; }

inline juce::String metricZeroLabel (const juce::String& name, const juce::String& value, const juce::String& unit)
{ return name + " 0 = " + value + " " + unit; }

inline juce::Rectangle<float> footerCell (juce::Rectangle<float> row, ivory::Plate plate, float width)
{
    if (width <= 0.0f || width > row.getWidth()) return {};
    const auto x = juce::jlimit (row.getX(), row.getRight() - width, plate.area.getCentreX() - width / 2.0f);
    return { x, row.getY(), width, row.getHeight() };
}

inline void dialCaption (juce::Graphics& g, ivory::Plate plate, presentation::Context context,
                         const juce::String& text, juce::Point<float> at, float size, bool mono = false,
                         bool strong = false)
{
    if (plate.area.isEmpty() || text.isEmpty()) return;
    const auto panel = plate.map (ivory::window.reduced (4.0f, 2.0f));
    auto font = mono ? monoFont (context, typography::TextRole::axis, typography::Composition::instrument)
                     : labelFont (context, typography::TextRole::axis, typography::Composition::instrument);
    font = minimumLabelFont (font, juce::jmax (12.0f, size * plate.scale()), true)
               .withStyle (strong ? juce::Font::bold : juce::Font::plain);
    const auto width = std::ceil (mono ? tabularTextWidth (font, text) : font.getStringWidthFloat (text)) + 2.0f;
    const auto pos = plate.map (at);
    if (width > panel.getWidth()) return;
    const juce::Rectangle<float> cell (juce::jlimit (panel.getX(), panel.getRight() - width, pos.x - width / 2.0f),
        pos.y - font.getHeight() / 2.0f, width, font.getHeight());
    if (!panel.contains (cell)) return;
    g.setColour (juce::Colour (ivory::ink)); g.setFont (minimumLabelFont (font, font.getHeight()));
    if (mono) drawTabularText (g, font, text, cell, juce::Justification::centred);
    else text_style::drawText (g, text, cell, juce::Justification::centred, false, text_style::LabelPolicy::fixed);
}

inline void paintBody (juce::Graphics& g, ivory::Plate plate)
{
    if (!plate.area.isEmpty())
        g.drawImage (ivory::plateBody (plate.compact()), plate.area, juce::RectanglePlacement::stretchToFit);
}

template <size_t N>
inline void paintTicks (juce::Graphics& g, ivory::Plate plate, float zero,
                        const std::array<std::pair<float, juce::String>, N>& numbers,
                        presentation::Context context)
{
    if (plate.area.isEmpty()) return;
    const auto gold = juce::Colour (0xff6f5320), ink = juce::Colour (ivory::ink);
    const auto area = plate.map (ivory::window.reduced (3.0f));
    const auto point = [&] (float p, float radius) { return plate.map (ivory::radial (ivory::angleDegrees (p), radius)); };
    const auto width = juce::jmax (0.75f, plate.scale() * 1.4f);
    {
        const juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (area.getSmallestIntegerContainer());
        const auto curve = ivory::arc (-44.0f, 44.0f, 149.0f);
        g.setColour (ink); g.strokePath (curve, juce::PathStrokeType (1.6f), plate.transform());
        for (int i = 0; i <= 16; ++i)
        {
            const auto p = static_cast<float> (i) / 16.0f;
            g.drawLine ({ point (p, 148.0f), point (p, i % 4 == 0 ? 159.0f : 154.0f) }, width);
        }
        g.setColour (gold); g.drawLine ({ point (zero, 145.0f), point (zero, 161.0f) }, width * 1.7f);
    }
    context.referenceCompact = true;
    const auto font = minimumLabelFont (labelFont (context, typography::TextRole::axis, typography::Composition::instrument),
                                        juce::jmax (12.0f, 14.0f * plate.scale()), true).withStyle (juce::Font::bold);
    std::array<juce::Rectangle<float>, N> boxes {};
    size_t used = 0;
    for (const auto& n : numbers)
    {
        if (n.second.isEmpty()) continue;
        const auto at = point (n.first, 174.0f);
        const auto w = std::ceil (tabularTextWidth (font, n.second)) + 2.0f, h = font.getHeight();
        if (w > area.getWidth() || h > area.getHeight()) continue;
        const juce::Rectangle<float> box (juce::jlimit (area.getX(), area.getRight() - w, at.x - w / 2.0f),
                         juce::jlimit (area.getY(), area.getBottom() - h, at.y - h / 2.0f), w, h);
        if (std::any_of (boxes.begin(), boxes.begin() + used, [&] (auto b) { return b.expanded (1.0f).intersects (box); })) continue;
        boxes[used++] = box;
        g.setColour (n.first == zero ? gold : ink);
        g.setFont (minimumLabelFont (font, font.getHeight()));
        text_style::drawText (g, n.second, box, juce::Justification::centred, false, text_style::LabelPolicy::fixed);
    }
}

inline void paintBand (juce::Graphics& g, ivory::Plate plate, float from, float to)
{
    if (plate.area.isEmpty() || from > to) return;
    const juce::Graphics::ScopedSaveState saved (g);
    g.reduceClipRegion (plate.map (ivory::window).getSmallestIntegerContainer());
    g.setColour (juce::Colour (0xff265d60));
    g.strokePath (ivory::arc (ivory::angleDegrees (from), ivory::angleDegrees (to), 134.0f),
                  juce::PathStrokeType (4.4f), plate.transform());
}

inline void paintCompanion (juce::Graphics& g, ivory::Plate plate, float normalized, juce::Colour colour,
                            bool withShadow = false)
{
    if (plate.area.isEmpty()) return;
    const auto angle = ivory::angleDegrees (normalized);
    const juce::Graphics::ScopedSaveState saved (g);
    g.reduceClipRegion (plate.map (ivory::window).getSmallestIntegerContainer());
    const auto from = ivory::radial (angle, 44.0f), to = ivory::radial (angle, 149.0f);
    if (withShadow)
    {
        const juce::Point<float> offset (4.0f, 3.0f);
        const juce::Line<float> shadow (plate.map (from + offset), plate.map (to + offset));
        g.setColour (juce::Colour (40, 26, 6).withAlpha (0.08f));
        g.drawLine (shadow, 3.0f * plate.scale());
        g.setColour (juce::Colour (40, 26, 6).withAlpha (0.16f));
        g.drawLine (shadow, 1.5f * plate.scale());
    }
    g.setColour (colour);
    g.drawLine ({ plate.map (from), plate.map (to) },
                 juce::jmax (0.75f, 1.25f * plate.scale()));
}

inline void paintTop (juce::Graphics& g, ivory::Plate plate)
{
    ivory::paintReflection (g, plate);
    ivory::paintDome (g, plate);
}
}
