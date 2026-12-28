#include "HyphaDisplayNumber.h"
#include "HyphaLuFacePainter.h"

#include "HyphaMeterGlass.h"
#include "HyphaIvoryAltFace.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"
#include "HyphaVuNeedlePainter.h"

#include <array>
#include <cmath>

namespace hypha::hybrid_vu::lu_face
{
namespace
{
using needle_painter::dialGeometry;
using needle_painter::dialPoint;
using needle_painter::DialGeometry;

const auto ivory = COL_FLORA_BR.interpolatedWith (COL_NORMAL, 0.34f);
// The set's band stays behind the needles and figures: a solid, darker tone of the Reference cyan.
const auto bandColour = COL_SPECTRUM_DELTA.interpolatedWith (BG, 0.52f);

float scaled (float value, float width, float minimum = 0.7f) noexcept
{
    return juce::jmax (minimum, value * width / 900.0f);
}

bool compactFace (juce::Rectangle<int> bounds) noexcept { return bounds.getWidth() * 0.964f < 410.0f; }

constexpr auto instrument = typography::Composition::instrument;
using typography::TextRole;

// The face reads at the 12 px floor the Reference pages use, at every editor size.
presentation::Context faceContext (presentation::Context context) noexcept
{
    context.referenceCompact = true;
    return context;
}

void note (std::vector<TextBox>* trace, const juce::String& text, juce::Rectangle<float> area, const juce::Font& font)
{
    if (trace != nullptr) trace->push_back ({ text, area, font.getHeight() });
}

void drawFigures (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area,
                  const presentation::Context& context, TextRole role, juce::Colour colour,
                  juce::Justification justification, std::vector<TextBox>* trace)
{
    const auto font = monoFont (context, role, instrument);
    g.setColour (colour);
    drawTabularText (g, font, text, area, justification);
    note (trace, text, area, font);
}

// A name or a label that stays as written (a song title is never translated).
void drawFixed (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area,
                const presentation::Context& context, TextRole role, juce::Colour colour,
                juce::Justification justification, std::vector<TextBox>* trace, float tracking = 0.0f)
{
    g.setColour (colour);
    g.setFont (labelFont (context, role, instrument).withExtraKerningFactor (tracking));
    text_style::drawText (g, text, area, justification, true, text_style::LabelPolicy::fixed);
    note (trace, text, area, labelFont (context, role, instrument));
}

juce::Point<float> along (const DialGeometry& dial, float normalized, float reach)
{
    return dial.pivot + (dialPoint (dial, normalized) - dial.pivot) * reach;
}

void paintBand (juce::Graphics& g, const DialGeometry& dial, float width, const lu_needle::Facts& facts)
{
    const auto zero = facts.playedZero();
    if (! facts.band.valid() || ! std::isfinite (zero)) return;
    const auto low = facts.band.lowLufs - zero, high = facts.band.highLufs - zero;
    if (high < lu_needle::scaleLowLu || low > lu_needle::scaleHighLu) return; // the whole range is off the scale
    const auto from = lu_needle::normalized (low), to = lu_needle::normalized (high);
    juce::Path band;
    constexpr int steps = 24;
    for (int step = 0; step <= steps; ++step)
    {
        const auto point = along (dial, juce::jmap (static_cast<float> (step) / steps, from, to), 0.925f);
        if (step == 0) band.startNewSubPath (point); else band.lineTo (point);
    }
    g.setColour (bandColour);
    g.strokePath (band, juce::PathStrokeType (scaled (9.0f, width, 3.5f), juce::PathStrokeType::curved,
                                              juce::PathStrokeType::butt));
}

void paintNeedle (juce::Graphics& g, const DialGeometry& dial, float width, Needle needle, float normalized)
{
    if (needle == Needle::own)
    {
        const auto end = along (dial, normalized, 1.11f);
        g.setColour (COL_FLORA_BR.withAlpha (0.20f));
        g.drawLine ({ dial.pivot, end }, scaled (5.2f, width, 1.5f));
        g.setColour (ivory.brighter (0.09f));
        g.drawLine ({ dial.pivot, end }, scaled (2.7f, width, 0.95f));
        return;
    }
    // The two companions are thinner and stop at the arc, so the main needle is never mistaken.
    g.setColour (needleColour (needle));
    g.drawLine ({ dial.pivot, along (dial, normalized, 1.0f) }, scaled (1.8f, width, 1.0f));
}

struct LegendItem { const char* name; Needle needle; };

float legendItemWidth (const juce::Font& font, const LegendItem& item)
{ return font.getHeight() * 1.45f + std::ceil (font.getStringWidthFloat (item.name)) + 2.0f; }

float legendWidth (const juce::Font& font, const std::vector<LegendItem>& items)
{
    auto width = 0.0f;
    for (const auto& item : items) width += legendItemWidth (font, item) + (width > 0.0f ? font.getHeight() * 0.9f : 0.0f);
    return width;
}

void paintLegend (juce::Graphics& g, juce::Rectangle<float> row, const std::vector<LegendItem>& items,
                  const presentation::Context& context, std::vector<TextBox>* trace, bool ivoryFace = false)
{
    const auto font = labelFont (context, TextRole::legend, instrument);
    const auto swatch = font.getHeight() * 1.1f, gap = font.getHeight() * 0.35f;
    auto x = row.getX();
    for (const auto& item : items)
    {
        const auto textWidth = std::ceil (font.getStringWidthFloat (item.name)) + 2.0f;
        if (x + swatch + gap + textWidth > row.getRight() + 0.5f) break;
        g.setColour (ivoryFace && item.needle != Needle::own
            ? juce::Colour (item.needle == Needle::pre ? ivory_alt::companionPre : ivory_alt::companionRef)
            : needleColour (item.needle));
        g.fillRect (juce::Rectangle<float> (x, row.getCentreY() - 1.0f, swatch, item.needle == Needle::own ? 3.0f : 2.0f));
        drawFixed (g, item.name, { x + swatch + gap, row.getY(), textWidth, row.getHeight() }, context,
                   TextRole::legend, COL_TEXT_SECONDARY, juce::Justification::centredLeft, trace);
        x += swatch + gap + textWidth + font.getHeight() * 0.9f;
    }
}

// The Reference zero stands on the glass, above the gold rim and inside its curved corners: one row below
// both hubs, and at the small sizes two rows between them.
void paintZeroText (juce::Graphics& g, juce::Rectangle<int> bounds, const Frame& view, bool compact,
                    std::vector<TextBox>* trace, std::optional<juce::Rectangle<float>> footer = {})
{
    namespace glass = metric_face::glass;
    const auto context = faceContext (view.vu.presentation);
    const auto font = labelFont (context, TextRole::legend, instrument);
    const auto line = juce::jmax (12, static_cast<int> (std::ceil (font.getHeight())));
    const auto floorPixel = static_cast<int> (std::floor (glass::y (bounds, glass::bottom)));
    const auto edge = compact ? glass::pairedHubs[0] + glass::hubRadius
                              : glass::inset (glass::row (bounds, static_cast<float> (floorPixel) - static_cast<float> (line) * 0.2f));
    const auto right = compact ? glass::pairedHubs[1] - glass::hubRadius : glass::width - edge;
    auto plate = footer ? footer->withTop (footer->getBottom() - static_cast<float> (line))
                       : glass::band (bounds, edge, right, floorPixel - line, floorPixel).toFloat();
    const auto upper = plate.translated (0.0f, static_cast<float> (-line)); // the row above, at the small sizes
    if (view.facts.zero == lu_needle::Zero::noSong)
    {
        const auto text = text_style::shownText (view.vu.role == observatory::Role::post
            ? "CHOOSE A SONG IN B OR C" : "CHOOSE A SONG IN POST REFERENCE");
        const bool two = compact && text_style::shownWidth (font, text, text_style::LabelPolicy::fixed) > plate.getWidth();
        const auto rows = two ? metric_face::twoRows (text, font, plate.getWidth()) : std::array<juce::String, 2> { juce::String(), text };
        if (two) drawFixed (g, rows[0], upper, context, TextRole::legend, COL_NORMAL, juce::Justification::centred, trace);
        drawFixed (g, rows[1], plate, context, TextRole::legend, COL_NORMAL, juce::Justification::centred, trace);
        return;
    }
    const bool delta = ! compact && std::isfinite (view.reading.postMinusPre);
    const float width = plate.getWidth();
    const auto name = compact ? upper : plate.removeFromLeft (width * 0.32f);
    drawFixed (g, "0 = " + displayableText (view.facts.song), name, context,
        TextRole::legend, ivory, compact ? juce::Justification::centred : juce::Justification::centredLeft, trace);
    if (view.facts.zero != lu_needle::Zero::ready)
    {
        g.setColour (COL_NORMAL); g.setFont (labelFont (context, TextRole::legend, instrument));
        text_style::drawText (g, "NOT MEASURED IN KIRIN OS", plate,
                              compact ? juce::Justification::centred : juce::Justification::centredRight, true);
        note (trace, "NOT MEASURED IN KIRIN OS", plate, font); return;
    }
    auto value = plate.removeFromLeft (compact ? plate.getWidth() : width * 0.18f);
    drawFigures (g, hypha::display_number::fixedAscii (view.facts.zeroLufs, 1) + " LUFS", value, context, TextRole::legend,
        COL_NORMAL, juce::Justification::centred, trace);
    if (compact) return;
    const auto mono = view.facts.playedOffsetLu > 0.005
        ? "MONO +" + hypha::display_number::fixedAscii (view.facts.playedOffsetLu, 1) : juce::String();
    if (view.facts.samePlace == lu_needle::SamePlace::noValueHere)
    {
        // Missing-reference guidance takes the comparison slot, not the mono-zero explanation.
        if (mono.isNotEmpty())
            drawFixed (g, mono, plate.removeFromLeft (std::ceil (font.getStringWidthFloat (mono)) + 6.0f),
                context, TextRole::legend, COL_NORMAL, juce::Justification::centredLeft, trace);
        g.setColour (COL_NORMAL); g.setFont (labelFont (context, TextRole::legend, instrument));
        text_style::drawText (g, "REF: NO VALUE HERE", plate, juce::Justification::centredRight, true);
        note (trace, "REF: NO VALUE HERE", plate, font);
        return;
    }
    // The legend keeps what it needs at the right, and POST - PRE stands before it.
    std::vector<LegendItem> items;
    if (std::isfinite (view.reading.samePlace)) items.push_back ({ "REF", Needle::samePlace });
    if (std::isfinite (view.reading.pre)) items.push_back ({ "PRE", Needle::pre });
    if (delta)
    {
        const auto text = juce::String ("POST - PRE") + "  " + lu_needle::signedLu (view.reading.postMinusPre) + " LU";
        const auto needed = std::ceil (font.getStringWidthFloat (text)) + 4.0f;
        const auto after = mono.isNotEmpty() ? std::ceil (font.getStringWidthFloat (mono)) + 4.0f : legendWidth (font, items);
        drawFixed (g, text, plate.removeFromLeft (juce::jmax (needed, juce::jmin (width * 0.30f, plate.getWidth() - after - font.getHeight() * 0.5f))),
            context, TextRole::legend, COL_NORMAL, juce::Justification::centredRight, trace);
        plate.removeFromLeft (font.getHeight() * 0.5f);
    }
    if (mono.isNotEmpty())
        drawFixed (g, mono, plate, context, TextRole::legend, COL_NORMAL, juce::Justification::centredRight, trace);
    else
        paintLegend (g, plate, items, context, trace);
}

}

juce::Colour needleColour (Needle needle) noexcept
{
    return needle == Needle::own ? ivory : needle == Needle::pre ? COL_SPECTRUM_PRE : COL_SPECTRUM_DELTA;
}

juce::Rectangle<int> dialBounds (juce::Rectangle<int> bounds)
{
    const auto face = needle_painter::faceBounds (bounds);
    return face.getSmallestIntegerContainer().getIntersection (bounds);
}

juce::Point<float> needlePoint (juce::Rectangle<int> bounds, float normalized, float reach, int channel)
{
    return along (dialGeometry (needle_painter::faceBounds (bounds), channel), normalized, reach);
}

static float ivoryLuLine (const State& state)
{
    return std::ceil (labelFont (faceContext (state.presentation), TextRole::legend, instrument).getHeight());
}

void paintIvoryLuScale (juce::Graphics& g, juce::Rectangle<int> bounds, const State& state)
{
    const auto layout = ivory_alt::layout (bounds, state.role, ivoryLuLine (state));
    const auto zero = lu_needle::normalized (0.0);
    std::array<std::pair<float, juce::String>, 8> numbers {{
        { zero, "0" }, { 0.0f, "-18" }, { 1.0f, "+9" }, { lu_needle::normalized (-12.0), "-12" },
        { lu_needle::normalized (-6.0), "-6" }, { lu_needle::normalized (-3.0), "-3" },
        { lu_needle::normalized (3.0), "+3" }, { lu_needle::normalized (6.0), "+6" }
    }};
    if (bounds.getWidth() < 600) for (size_t i = 3; i < numbers.size(); ++i) numbers[i].second.clear();
    for (int c = 0; c < layout.count; ++c)
    {
        const auto plate = layout.plates[static_cast<size_t> (c)];
        ivory_alt::paintBody (g, plate);
        ivory_alt::paintTicks (g, plate, zero, numbers, state.presentation);
    }
}

static void paintIvoryLuLive (juce::Graphics& g, juce::Rectangle<int> bounds, const Frame& view,
                             std::vector<TextBox>* trace)
{
    const auto layout = ivory_alt::layout (bounds, view.vu.role, ivoryLuLine (view.vu));
    const bool isPre = view.vu.role == observatory::Role::pre;
    const auto left = layout.plates[0], right = layout.plates[1];
    const auto zero = view.facts.playedZero();
    if (view.facts.band.valid() && std::isfinite (zero))
    {
        const auto low = view.facts.band.lowLufs - zero, high = view.facts.band.highLufs - zero;
        if (high >= lu_needle::scaleLowLu && low <= lu_needle::scaleHighLu)
            ivory_alt::paintBand (g, isPre ? left : right, lu_needle::normalized (low), lu_needle::normalized (high));
    }
    if (!isPre)
    {
        if (std::isfinite (view.reading.pre)) ivory_alt::paintCompanion (g, left, view.pre, juce::Colour (ivory_alt::companionPre), true);
        if (std::isfinite (view.reading.samePlace))
            ivory_alt::paintCompanion (g, left, view.samePlace, juce::Colour (ivory_alt::companionRef), true);
        hybrid_vu::ivory::paintNeedle (g, right, view.integrated, std::isfinite (view.integratedLu));
    }
    hybrid_vu::ivory::paintNeedle (g, left, view.own, std::isfinite (view.reading.own));
    const auto context = faceContext (view.vu.presentation);
    const auto narrowFace = ivory_alt::isSmall (bounds);
    const auto momentary = juce::String (lu_needle::windowLabel (view.window));
    const auto ownText = momentary + " " + lu_needle::signedLu (view.reading.own);
    const auto iText = "I " + lu_needle::signedLu (view.integratedLu);
    for (int c = 0; c < layout.count; ++c)
    {
        const auto plate = layout.plates[static_cast<size_t> (c)];
        ivory_alt::paintTop (g, plate);
        ivory_alt::dialCaption (g, plate, context, "LU", { 150.0f, narrowFace ? 127.0f : 117.0f }, 26.0f);
        if (!narrowFace)
            ivory_alt::dialCaption (g, plate, context, c == 0 ? ownText : iText,
                                    { 150.0f, 141.0f }, 13.0f, true);
        if (bounds.getWidth() >= 600 && view.facts.zero == lu_needle::Zero::ready)
            ivory_alt::dialCaption (g, plate, context, "0 = " + hypha::display_number::fixedAscii (view.facts.zeroLufs, 1) + " LUFS",
                                    { 225.0f, 158.0f }, 13.0f, false, true);
    }
    const auto font = labelFont (context, TextRole::legend, instrument);
    const auto row = [&] (juce::String text, juce::Rectangle<float> area, juce::Justification alignment, bool songName = false) {
        if (area.isEmpty() || text.isEmpty()) return;
        const auto textFont = songName ? ivory_alt::songNameFont (font, text) : ivory_alt::noticeFont (font, text);
        const auto shown = text_style::ellipsizedKeepingVersion (text, textFont, area.getWidth() - 2.0f);
        g.setColour (COL_NORMAL);
        text_style::drawMeasured (g, shown, area, textFont, alignment);
        note (trace, shown, area, textFont);
    };
    const auto song = "0 = " + displayableText (view.facts.song);
    const auto status = view.facts.zero == lu_needle::Zero::noSong
        ? text_style::shownText (isPre ? "CHOOSE A SONG IN POST REFERENCE" : "CHOOSE A SONG IN B OR C")
        : view.facts.zero == lu_needle::Zero::noValue ? text_style::shownText ("NOT MEASURED IN KIRIN OS") : juce::String();
    const auto mono = std::isfinite (zero) && view.facts.playedOffsetLu > 0.005
        ? "MONO +" + hypha::display_number::fixedAscii (view.facts.playedOffsetLu, 1) : juce::String();
    const auto noFollowValue = view.facts.samePlace == lu_needle::SamePlace::noValueHere
        ? text_style::shownText ("REF: NO VALUE HERE") : juce::String();
    const bool preIntegrated = isPre && std::isfinite (view.integratedLu);
    if (isPre && !narrowFace)
    {
        const auto line = ivoryLuLine (view.vu);
        const auto reference = layout.sideLeft.withSizeKeepingCentre (layout.sideLeft.getWidth(), line);
        const auto value = layout.sideRight.withSizeKeepingCentre (layout.sideRight.getWidth(), line);
        // A notice wider than the plate side takes two rows at the same size; it is never cut.
        const bool two = view.facts.zero == lu_needle::Zero::noSong
            && status.startsWith ("CHOOSE A SONG IN ")
            && text_style::shownWidth (ivory_alt::noticeFont (font, status), status, text_style::LabelPolicy::fixed)
                   > reference.getWidth() - 2.0f;
        if (two)
        {
            row ("CHOOSE A SONG", reference, juce::Justification::centred);
            row (status.fromFirstOccurrenceOf ("CHOOSE A SONG ", false, false), reference.translated (0.0f, line),
                 juce::Justification::centred);
        }
        else
            row (status.isEmpty() ? song : status, reference, juce::Justification::centred, status.isEmpty());
        row (ownText, value, juce::Justification::centred);
        if (preIntegrated) row (iText, value.translated (0.0f, line), juce::Justification::centred);
        if (mono.isNotEmpty()) row (mono, reference.translated (0.0f, line), juce::Justification::centred);
    }
    else
    {
        auto footer = layout.footer;
        if (narrowFace)
        {
            const auto values = !isPre || preIntegrated ? ownText + "   " + iText : ownText;
            const auto width = std::ceil (text_style::shownWidth (font, values, text_style::LabelPolicy::fixed)) + 7.0f;
            row (values, footer.removeFromLeft (juce::jmin (width, footer.getWidth())), juce::Justification::centredLeft);
        }
        if (status.isNotEmpty())
            row (status, footer, juce::Justification::centred);
        else
        {
            const auto wordWidth = [&] (const juce::String& word) {
                const auto wordFont = ivory_alt::noticeFont (font, word);
                return std::ceil (wordFont.getStringWidthFloat (word)) + 7.0f;
            };
            if (noFollowValue.isNotEmpty())
                row (noFollowValue, footer.removeFromRight (juce::jmin (wordWidth (noFollowValue), footer.getWidth())),
                     juce::Justification::centredRight);
            if (mono.isNotEmpty())
                row (mono, footer.removeFromLeft (juce::jmin (wordWidth (mono), footer.getWidth())),
                     juce::Justification::centredLeft);
            if (std::isfinite (view.reading.postMinusPre))
            {
                const auto delta = ivory_alt::luDeltaLabel (momentary, lu_needle::signedLu (view.reading.postMinusPre));
                const auto width = std::ceil (text_style::shownWidth (font, delta, text_style::LabelPolicy::fixed)) + 6.0f;
                footer.removeFromRight (8.0f);
                row (delta, footer.removeFromRight (juce::jmin (width, footer.getWidth())), juce::Justification::centredRight);
            }
            if (!narrowFace)
            {
                std::vector<LegendItem> entries;
                if (std::isfinite (view.reading.pre)) entries.push_back ({ "PRE", Needle::pre });
                if (std::isfinite (view.reading.samePlace)) entries.push_back ({ "REF", Needle::samePlace });
                const auto wanted = legendWidth (font, entries);
                const auto legend = ivory_alt::footerCell (footer, layout.plates[0], wanted);
                if (! legend.isEmpty())
                {
                    paintLegend (g, legend, entries, context, trace, true);
                    const auto before = footer.withRight (juce::jmax (footer.getX(), legend.getX() - 4.0f));
                    const auto after = footer.withLeft (juce::jmin (footer.getRight(), legend.getRight() + 4.0f));
                    const auto songWidth = ivory_alt::songNameFont (font, song).getStringWidthFloat (song) + 2.0f;
                    footer = before.getWidth() >= songWidth || before.getWidth() >= after.getWidth()
                        ? before : after;
                }
                row (song, footer, juce::Justification::centredLeft, true);
            }
        }
    }
    paintIvoryPeakLabels (g, bounds, view.vu);
}

void paintScale (juce::Graphics& g, juce::Rectangle<int> bounds, const State& state, std::vector<TextBox>* trace)
{
    const auto face = needle_painter::faceBounds (bounds);
    const auto width = face.getWidth();
    const bool compact = compactFace (bounds);
    for (int channel = 0; channel < 2; ++channel)
    {
    const auto dial = dialGeometry (face, channel);
    juce::Path arc;
    for (int step = 0; step <= 80; ++step)
    {
        const auto point = dialPoint (dial, step / 80.0f);
        if (step == 0) arc.startNewSubPath (point); else arc.lineTo (point);
    }
    g.setColour (ivory.withAlpha (0.10f));
    g.strokePath (arc, juce::PathStrokeType (scaled (4.5f, width)));
    g.setColour (ivory.withAlpha (0.90f));
    g.strokePath (arc, juce::PathStrokeType (scaled (2.35f, width)));

    for (int lu = static_cast<int> (lu_needle::scaleLowLu); lu <= static_cast<int> (lu_needle::scaleHighLu); ++lu)
    {
        const bool major = lu % 3 == 0 && lu != -15, zero = lu == 0;
        if (compact && lu % 3 != 0) continue;
        const auto position = lu_needle::normalized (lu);
        g.setColour (zero ? COL_FLORA_BR : ivory.withAlpha (major ? 0.98f : 0.76f));
        g.drawLine ({ dialPoint (dial, position), along (dial, position, zero ? 1.17f : major ? 1.13f : 1.065f) },
                    scaled (zero ? 3.6f : major ? 2.6f : 1.4f, width, zero ? 1.4f : 0.7f));
    }

    // Figures are placed in order of importance and one that would touch another is left out, so
    // the small sizes keep 0 and both ends and the large ones show every figure.
    const auto context = faceContext (state.presentation);
    const auto font = monoFont (context, TextRole::axis, instrument);
    constexpr std::array<int, 9> figures { 0, -18, 9, -9, 3, -3, 6, -6, -12 };
    std::vector<juce::Rectangle<float>> placed;
    for (const auto lu : figures)
    {
        const auto position = lu_needle::normalized (lu);
        const auto inner = dialPoint (dial, position);
        const auto edge = std::abs (position * 2.0f - 1.0f);
        const auto edgeLift = juce::jlimit (0.0f, 1.0f, (edge - 0.4f) / 0.6f);
        const juce::Point<float> centre (dial.pivot.x + (inner.x - dial.pivot.x) * (1.15f + edge * 0.05f),
                                         dial.pivot.y + (inner.y - dial.pivot.y) * (1.21f + edgeLift * edgeLift * 0.12f));
        const auto text = lu > 0 ? "+" + juce::String (lu) : juce::String (lu);
        const auto textWidth = std::ceil (tabularTextWidth (font, text)) + 2.0f;
        const juce::Rectangle<float> area (centre.x - textWidth * 0.5f, centre.y - font.getHeight() * 0.5f,
                                           textWidth, font.getHeight());
        bool free = true;
        for (const auto& other : placed) free = free && ! other.expanded (2.0f, 0.0f).intersects (area);
        if (! free) continue;
        placed.push_back (area);
        drawFigures (g, text, area, context, TextRole::axis, lu == 0 ? COL_FLORA_BR : ivory,
                     juce::Justification::centred, trace);
    }
    }
}

void paintLive (juce::Graphics& g, juce::Rectangle<int> bounds, const Frame& view, std::vector<TextBox>* trace)
{
    if (view.vu.material == meter_material::Material::ivory)
    {
        paintIvoryLuLive (g, bounds, view, trace);
        return;
    }
    const auto face = needle_painter::faceBounds (bounds);
    const auto width = face.getWidth();
    const bool compact = compactFace (bounds);
    const auto dial = dialGeometry (face, 0);
    const auto right = dialGeometry (face, 1);
    paintBand (g, right, width, view.facts);
    paintNeedle (g, right, width, Needle::own, view.integrated);
    if (std::isfinite (view.reading.samePlace)) paintNeedle (g, dial, width, Needle::samePlace, view.samePlace);
    if (std::isfinite (view.reading.pre)) paintNeedle (g, dial, width, Needle::pre, view.pre);
    paintNeedle (g, dial, width, Needle::own, view.own);

    const auto context = faceContext (view.vu.presentation);
    const auto readout = monoFont (context, TextRole::secondaryValue, instrument);
    const std::array<double, 2> values { view.reading.own, view.integratedLu };
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto item = dialGeometry (face, channel);
        const auto label = channel == 0 ? lu_needle::windowLabel (view.window) : "I";
        drawFigures (g, juce::String (label) + " " + lu_needle::signedLu (values[channel]),
            { item.pivot.x - item.radiusX * 0.62f, item.pivot.y - face.getHeight() * 0.285f,
              item.radiusX * 1.24f, juce::jmax (readout.getHeight(), scaled (42.0f, width, 14.0f)) },
            context, TextRole::secondaryValue, std::isfinite (values[channel]) ? COL_NORMAL : COL_TEXT_SECONDARY,
            juce::Justification::centred, trace);
    }
    paintZeroText (g, bounds, view, compact, trace);
}

void paint (juce::Graphics& g, juce::Rectangle<int> bounds, const Frame& view, std::vector<TextBox>* trace)
{
    if (view.vu.material == meter_material::Material::ivory)
    {
        paintVuStatic (g, bounds, view.vu);
        paintIvoryLuScale (g, bounds, view.vu);
        paintVuDynamic (g, bounds, view.vu);
        paintIvoryLuLive (g, bounds, view, trace);
        return;
    }
    paintStatic (g, bounds, view.vu);
    paintScale (g, bounds, view.vu, trace);
    paintDynamic (g, bounds, view.vu);
    paintLive (g, bounds, view, trace);
}
}
