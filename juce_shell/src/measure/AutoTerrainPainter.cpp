// Included once by HyphaMeasurePainter.cpp (shared product and headless renderer).
#include "MeasureLayout.h"
#include "../HyphaDisplayNumber.h"
#include "../HyphaTextStyle.h"
#include "../HyphaLanguage.h"
#include <array>
#include <cmath>
namespace hypha::measure_face
{
namespace plot
{
const juce::Colour gold { 0xffedcf96 }, muted { 0xffb1a590 }, cyan { 0xff69d9de };
const juce::Colour pre { 0xff968c80 }, blueGrey { 0xff8a94a6 };
const juce::Colour grid { 0xff453c30 }, paper { 0xff100e0b };
juce::String localStatus (const juce::String& text)
{
    for (const juce::String key : { "TAIL ACTIVE", "STOP", "POST MUTE", "CHECKING", "PRESS", "STANDBY" })
        if (text == key || text.startsWith (key + " "))
            return i18n::tr (key) + text.substring (key.length());
    return text;
}
// Numeric tokens only: preserve identifiers, wave names such as 2-TONE and saved values.
juce::String displaySigns (const juce::String& raw)
{
    auto out = raw;
    for (int at = raw.indexOfChar ('-'); at >= 0; at = raw.indexOfChar (at + 1, '-'))
        if ((at == 0 || juce::String (" ([=:<>/").containsChar (raw[at - 1]))
            && juce::CharacterFunctions::isDigit (raw[at + 1]))
            out = out.replaceSection (at, 1, display_number::withMinus ("-"));
    return out;
}
void label (juce::Graphics& g, const presentation::Context& c, const juce::String& text,
            Box bounds, juce::Colour ink, float size, juce::Justification align = juce::Justification::centredLeft)
{
    if (bounds.isEmpty()) return;
    g.setColour (ink);
    g.setFont (labelFont (c, typography::TextRole::readout, typography::Composition::visualization)
               .withHeight (juce::jmax (12.0f, size)));
    text_style::drawEllipsized (g, displaySigns (text), bounds, align);
}
void surface (juce::Graphics& g, Box r)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour { 0xff211b13 }, r.getCentre().toFloat(),
                                             paper, r.getTopLeft().toFloat(), true));
    g.fillRoundedRectangle (r.toFloat(), 5.0f);
}
juce::String number (double value, int decimals = 1)
{
    if (! std::isfinite (value)) return juce::String::fromUTF8 (u8"—");
    if (std::abs (value) < 0.5 * std::pow (10.0, -decimals)) value = 0.0;
    return display_number::withMinus (juce::String (value, decimals));
}
void line (juce::Graphics& g, Dot a, Dot b, juce::Colour colour, float width = 1.0f)
{
    g.setColour (colour);
    g.drawLine (juce::Line<float> { a, b }, width);
}

struct Terrain
{
    Box box;
    int rangeDb = 3;
    Terrain (Box b, const AutoSnapshot& snapshot) : box (b)
    {
        for (const auto& p : snapshot.points)
            if (visible (p, snapshot))
                rangeDb = juce::jmax (rangeDb, int (3.0 * std::ceil (juce::jmin (300.0, std::abs (p.delta)) / 3.0)));
    }
    static bool visible (const ObservedPoint& p, const AutoSnapshot& a)
    {
        if (! p.selectable() || p.selection.origin.run != a.run || p.selection.family != "LEVEL x FREQ") return false;
        const auto& step = p.selection.segments[p.selection.focus];
        return step.hz >= 20 && step.hz <= 22000 && step.peakDbfs >= -60 && step.peakDbfs <= 0;
    }
    Dot project (double hz, double level, double change) const noexcept
    {
        const auto u = float (std::log10 (hz / 20.0) / 3.0);
        const auto v = float ((60.0 + level) / 60.0);
        const auto z = float (juce::jlimit (0.0, 1.0, std::abs (change) / rangeDb));
        return { float (box.getX()) + float (box.getWidth()) * (0.81f * u + 0.16f * v),
                 float (box.getY()) + float (box.getHeight()) * (0.39f - 0.155f * u + 0.60f * v - 0.225f * z) };
    }
    Dot project (const ObservedPoint& p) const noexcept
    {
        const auto& step = p.selection.segments[p.selection.focus];
        return project (step.hz, step.peakDbfs, p.delta);
    }
};
void terrain (juce::Graphics& g, const presentation::Context& c, const AutoSnapshot& a, Box chart, bool compact)
{
    const Terrain plane (chart, a);
    const auto axis = [&] (double hz, double level) { return plane.project (hz, level, 0.0); };
    // A low contrast base plane remains visible behind holes. It carries no
    // observation, selection target, or contour across missing measurements.
    juce::Path base;
    base.startNewSubPath (axis (20, -60));
    base.lineTo (axis (20000, -60));
    base.lineTo (axis (20000, 0));
    base.lineTo (axis (20, 0));
    base.closeSubPath();
    g.setColour (blueGrey.withAlpha (0.075f));
    g.fillPath (base);
    for (int level = -60; level <= 0; level += 6)
    {
        const auto left = axis (20, level);
        line (g, left, axis (20000, level), grid.withAlpha (0.7f));
        if (! compact && level % 12 == 0)
            label (g, c, number (level, 0), { int (left.x) - 41, int (left.y) - 9, 35, 18 },
                   muted, 13, juce::Justification::centredRight);
    }
    for (const int hz : { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 })
    {
        const auto bottom = axis (hz, 0);
        line (g, axis (hz, -60), bottom, grid.withAlpha (0.65f));
        if (! compact && (hz == 20 || hz == 100 || hz == 1000 || hz == 10000 || hz == 20000))
            label (g, c, hz < 1000 ? juce::String (hz) : juce::String (hz / 1000) + "k",
                   { int (bottom.x) - 16, int (bottom.y) + 2, 32, 18 }, muted, 13, juce::Justification::centred);
    }
    if (compact)
    {
        // Outline both ranges outside the projection; no shrunken or overlapping ticks.
        auto baseLine = Box { chart.getX() - 4, chart.getBottom() + 2, chart.getWidth() + 8, 13 };
        label (g, c, juce::String::fromUTF8 (u8"20–20k Hz"), baseLine.removeFromLeft (55), muted, 12);
        label (g, c, juce::String::fromUTF8 (u8"−60…0 dBFS"), baseLine, muted, 12, juce::Justification::centredRight);
        label (g, c, juce::String::fromUTF8 (u8"|Δ| ") + juce::String (plane.rangeDb) + " dB",
               { chart.getRight() - 55, chart.getY() - 15, 59, 13 }, cyan, 12, juce::Justification::centredRight);
    }
    else
    {
        label (g, c, "dBFS", { chart.getX() - 34, chart.getY(), 55, 20 }, muted, 13);
        label (g, c, "Hz", { chart.getRight() + 8, chart.getBottom() - 38, 30, 20 }, muted, 13);
        label (g, c, juce::String::fromUTF8 (u8"|Δ|  ") + juce::String (plane.rangeDb) + " dB",
               { chart.getRight() - 70, chart.getY(), 102, 20 }, cyan, 13, juce::Justification::centredRight);
    }
    if (chart.getHeight() >= 240 && chart.getWidth() >= 300)
    {
        const auto x = chart.getRight() + 4;
        const auto top = chart.getY() + 24;
        for (int j = 0; j < 30; ++j)
        {
            g.setColour (cyan.withAlpha (0.11f + 0.55f * (1.0f - float (j) / 29.0f)));
            g.fillRect (x, top + j * 3, 6, 3);
        }
        label (g, c, juce::String (plane.rangeDb), { x + 9, top - 5, 26, 14 }, cyan, 12);
        label (g, c, "0", { x + 9, top + 80, 26, 14 }, muted, 12);
    }
    bool hasHoles = false;
    const auto drawHole = [&] (Dot unknown) {
        juce::Path marker;
        marker.startNewSubPath (unknown.translated (0.f, -2.2f));
        marker.lineTo (unknown.translated (2.2f, 0.f));
        marker.lineTo (unknown.translated (0.f, 2.2f));
        marker.lineTo (unknown.translated (-2.2f, 0.f));
        marker.closeSubPath();
        g.setColour (blueGrey.withAlpha (0.84f));
        g.strokePath (marker, juce::PathStrokeType (0.85f));
    };
    // Only observed adjacent corners form surfaces. A sparse or missing observation
    // leaves an actual break; no interpolated location is a result identity.
    std::array<std::array<const ObservedPoint*, 61>, 41> lattice {};
    std::array<std::array<bool, 61>, 41> holes {};
    for (const auto& p : a.points)
    {
        if (p.selection.origin.run != a.run || p.selection.family != "LEVEL x FREQ"
            || p.selection.focus >= p.selection.segments.size()) continue;
        const auto& step = p.selection.segments[p.selection.focus];
        if (! (step.hz >= 20 && step.hz <= 22000 && step.peakDbfs >= -60 && step.peakDbfs <= 0)) continue;
        const auto x = std::size_t (std::lround (std::log2 (step.hz / 20.0) * 6.0));
        const auto y = std::size_t (std::lround ((step.peakDbfs + 60.0) / 1.5));
        if (x > 60 || y > 40) continue;
        if (lattice[y][x] || ! Terrain::visible (p, a)) holes[y][x] = true;
        lattice[y][x] = holes[y][x] ? nullptr : &p;
        if (holes[y][x])
        {
            // Open diamonds are unmeasured positions on the grey reference
            // plane. They never become a vertex of the measured surface.
            const auto unknown = axis (step.hz, step.peakDbfs);
            drawHole (unknown);
            hasHoles = true;
        }
    }
    if (hasHoles)
    {
        drawHole ({ float (chart.getX()) + (compact ? 0.f : 52.f), float (chart.getY()) - (compact ? 8.f : 6.f) });
        label (g, c, i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"未測定")
                                                              : juce::String (compact ? "Missing" : "Unmeasured"),
               compact ? Box { chart.getX() + 6, chart.getY() - 15, chart.getWidth() - 61, 13 }
                       : Box { chart.getX() + 61, chart.getY() - 15, 114, 18 }, muted, compact ? 12.f : 13.f);
    }
    // The illuminated slice is an observed row, not a fitted line or a new hit area.
    std::size_t ridgeRow = lattice.size();
    double strongest = -1.;
    for (std::size_t y = 0; y < lattice.size(); ++y)
    {
        double peak = 0.;
        std::size_t n = 0;
        for (const auto* point : lattice[y])
            if (point && ! point->varying) { peak = std::max (peak, std::abs (point->delta)); ++n; }
        if (n >= 2 && peak > strongest) { strongest = peak; ridgeRow = y; }
    }
    std::vector<std::pair<Dot, Dot>> ridge;
    for (std::size_t y = 0; y < lattice.size(); ++y)
        for (std::size_t x = 0; x < lattice[y].size(); ++x)
        {
            const auto* p = lattice[y][x];
            if (p == nullptr) continue;
            const auto pos = plane.project (*p);
            if (p->varying)
            {
                const auto& step = p->selection.segments[p->selection.focus];
                line (g, plane.project (step.hz, step.peakDbfs, p->low),
                         plane.project (step.hz, step.peakDbfs, p->high), cyan.withAlpha (0.42f), 3.0f);
                continue;
            }
            const auto nearest = [&] (std::size_t dx, std::size_t dy) -> std::size_t {
                for (std::size_t k = 1; k <= 4 && dx * k <= x && dy * k <= y; ++k)
                {
                    if (holes[y - k * dy][x - k * dx]) break;
                    const auto* q = lattice[y - k * dy][x - k * dx];
                    if (q != nullptr) return q->varying ? 0 : k;
                    if ((dx && (x - k) % 2 == 0) || (dy && (y - k) % 4 == 0)) break;
                }
                return 0;
            };
            auto dx = nearest (1, 0), dy = nearest (0, 1);
            const float strength = float (juce::jmin (1.0, std::abs (p->delta) / plane.rangeDb));
            bool blocked = false;
            if (dx && dy)
                for (auto v = y - dy; v <= y; ++v)
                    for (auto u = x - dx; u <= x; ++u)
                        blocked |= holes[v][u] || (lattice[v][u] && lattice[v][u]->varying);
            if (dx && dy && ! blocked && lattice[y - dy][x - dx] && ! lattice[y - dy][x - dx]->varying)
            {
                juce::Path cell;
                cell.startNewSubPath (pos);
                cell.lineTo (plane.project (*lattice[y][x - dx]));
                cell.lineTo (plane.project (*lattice[y - dy][x - dx]));
                cell.lineTo (plane.project (*lattice[y - dy][x]));
                cell.closeSubPath();
                // Front edge catches more light. Hue follows height at each corner.
                const auto shade = [&] (const ObservedPoint* l, const ObservedPoint* r, std::size_t row) {
                    const auto h = float (juce::jmin (1., (std::abs (l->delta) + std::abs (r->delta)) / (2. * plane.rangeDb)));
                    const float depth = float (row) / 40.f;
                    const float face = juce::jmax (0.f, (depth - 0.68f) / 0.32f);
                    const float light = juce::jmin (1.f, 0.025f + depth * 0.07f + h * 0.61f + face * face * 0.68f);
                    return juce::Colour (0xff171715).interpolatedWith (cyan, light);
                };
                const auto back = plane.project (*lattice[y - dy][x]);
                const auto top = shade (lattice[y - dy][x - dx], lattice[y - dy][x], y - dy);
                const auto bottom = shade (lattice[y][x - dx], p, y);
                if (pos.getDistanceFrom (back) < 0.1f) g.setColour (bottom);
                else g.setGradientFill (juce::ColourGradient (top, back, bottom, pos, false));
                g.fillPath (cell);
                // Isolines are decoration only, never part of the selection map.
                const ObservedPoint* corners[] { p, lattice[y][x - dx], lattice[y - dy][x - dx], lattice[y - dy][x] };
                for (int band = 1; band < 8; ++band)
                {
                    const double height = plane.rangeDb * band / 8.0;
                    std::array<Dot, 4> crossing {};
                    int count = 0;
                    for (int k = 0; k < 4; ++k)
                    {
                        const auto& from = *corners[k];
                        const auto& to = *corners[(k + 1) % 4];
                        const auto a0 = std::abs (from.delta), a1 = std::abs (to.delta);
                        if ((a0 < height) == (a1 < height)) continue;
                        const auto start = plane.project (from);
                        crossing[std::size_t (count++)] = start + (plane.project (to) - start)
                            * float ((height - a0) / (a1 - a0));
                    }
                    if (count == 2) line (g, crossing[0], crossing[1], cyan.withAlpha (0.19f), 0.7f);
                }
            }
            if (dx)
            {
                const auto left = plane.project (*lattice[y][x - dx]);
                if (y == ridgeRow) ridge.emplace_back (pos, left);
                line (g, pos, left, gold.withAlpha (0.22f + strength * 0.08f), 0.72f);
            }
            if (dy) line (g, pos, plane.project (*lattice[y - dy][x]), gold.withAlpha (0.18f), 0.65f);
            const auto radius = p->refined ? 1.05f : 0.65f;
            g.setColour (cyan.withAlpha (p->refined ? 0.44f : 0.20f));
            g.fillEllipse (pos.x - radius, pos.y - radius, 2 * radius, 2 * radius);
        }
    for (const auto& edge : ridge)
    {
        line (g, edge.first, edge.second, cyan.withAlpha (0.065f), 11.f);
        line (g, edge.first, edge.second, cyan.withAlpha (0.17f), 5.f);
        line (g, edge.first, edge.second, cyan, 1.65f);
    }
}
}
std::optional<PointId> MeasurePresentation::hitTestResult (Dot pos, const MeasureLayout& layout) const
{
    if (! layout.drawsInventory()) return {};
    if (layout.rail.toFloat().contains (pos))
    {
        const auto first = juce::jmax (0, page) * layout.pageSize();
        const auto count = juce::jmin (layout.pageSize(), int (automatic.rows.size()) - first);
        for (int i = 0; i < count; ++i)
            if (layout.row (i, count).toFloat().contains (pos))
            {
                const auto& entry = automatic.rows[std::size_t (first + i)];
                if (entry.reading.isNotEmpty() && automatic.lookup (entry.origin)) return entry.origin;
                return {};
            }
    }
    if (! layout.drawsTerrain() || ! layout.main.toFloat().contains (pos)) return {};
    const plot::Terrain plane (layout.chart, automatic);
    float best = 4.0f;
    std::optional<PointId> hit;
    for (const auto& p : automatic.points)
    {
        if (! plot::Terrain::visible (p, automatic)) continue;
        const auto d = plane.project (p).getDistanceFrom (pos);
        if (d < best)
        {
            best = d;
            hit = p.selection.origin;
        }
        else if (std::abs (d - best) < 0.001f) hit.reset();
    }
    return hit && automatic.lookup (*hit) ? hit : std::nullopt;
}
}
