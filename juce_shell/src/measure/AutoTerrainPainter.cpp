// Included once by HyphaMeasurePainter.cpp (shared product and headless renderer).
#include "MeasureLayout.h"
#include "StepWords.h"
#include "AutoTerrainRaster.h"
#include "AutoCurrentTerrainHint.h"
#include "AutoTerrainLargestChange.h"
#include "../HyphaDisplayNumber.h"
#include "../HyphaTextStyle.h"
#include "../HyphaLanguage.h"
#include "SignalPartialStatus.h"
#include <array>
#include <cmath>
#include <limits>
#include <vector>
namespace hypha::measure_face
{
namespace plot
{
const juce::Colour gold { 0xffedcf96 }, muted { 0xffb1a590 }, cyan { 0xff69d9de };
const juce::Colour pre { 0xff968c80 }, blueGrey { 0xff8a94a6 };
const juce::Colour grid { 0xff453c30 }, paper { 0xff100e0b };
juce::String localStatus (const juce::String& text)
{
    if (text == "COMPLETE HW UNCALIBRATED")
        return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"測定完了・外部機器未校正") : juce::String::fromUTF8 ("Measurement complete · Hardware not calibrated");
    if (text == "HOLD")
        return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"表示の更新待ち") : juce::String ("Waiting for updates");
    if (const auto partial = partialStatusText (text); partial.isNotEmpty()) return partial;
    if (const auto sentence = stepSentence (text); sentence.isNotEmpty()) return sentence;
    for (const juce::String key : { "TAIL ACTIVE", "STOP", "CHECKING", "STANDBY", "Settings changed. Measuring from the start.", "Measuring again from the start.", "The level has not settled." })
        if (text == key || text.startsWith (key + " ")) return i18n::tr (key) + text.substring (key.length());
    if (text == "COMPLETE")
        return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"測定完了") : juce::String ("Measurement complete");
    // A floor bound ("  < -144 dBFS") follows the reason: translate the reason alone.
    if (const auto at = text.indexOf ("  < "); at > 0) return i18n::tr (text.substring (0, at)) + text.substring (at);
    return text;
}
// Numeric tokens only: preserve identifiers, wave names such as 2-TONE and saved values.
juce::String displaySigns (const juce::String& raw)
{
    auto out = raw;
    const auto before = juce::String::fromUTF8 (u8" ([=:<>/（：／"); // 日本語の文の全角の括弧・コロンの後も同じ
    for (int at = raw.indexOfChar ('-'); at >= 0; at = raw.indexOfChar (at + 1, '-'))
        if ((at == 0 || before.containsChar (raw[at - 1]))
            && juce::CharacterFunctions::isDigit (raw[at + 1]))
            out = out.replaceSection (at, 1, display_number::withMinus ("-"));
    return out;
}
void label (juce::Graphics& g, const presentation::Context& c, const juce::String& text,
            Box bounds, juce::Colour ink, float size, juce::Justification align = juce::Justification::centredLeft)
{
    if (bounds.isEmpty()) return;
    g.setColour (ink);
    g.setFont (labelFont (labelFont (c, typography::TextRole::readout, typography::Composition::visualization),
                          juce::jmax (12.0f, size)));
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
    return display_number::fixed (value, decimals);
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
    // Front view of the floor: frequency runs level from left to right, -60 dBFS
    // lies at the back and 0 dBFS at the front. The front edge is wider than the
    // back edge; a parallel projection made the front look shorter (owner 12-19).
    // The map is projective, so straight grid lines and cell edges stay straight.
    static constexpr float backScale = 0.70f, frontWidth = 0.94f;
    static constexpr float frontY = 0.99f, backY = 0.32f, lift = 0.30f;
    static float depthScale (double level) noexcept
    {
        const auto v = float (juce::jlimit (0.0, 1.0, (60.0 + level) / 60.0));
        return 1.0f / (1.0f + (1.0f / backScale - 1.0f) * (1.0f - v));
    }
    Dot project (double hz, double level, double change) const noexcept
    {
        const auto u = float (std::log10 (hz / 20.0) / 3.0);
        const auto s = depthScale (level);
        const auto z = float (juce::jlimit (0.0, 1.0, std::abs (change) / rangeDb));
        constexpr auto horizon = (backY - frontY * backScale) / (1.0f - backScale);
        return { float (box.getX()) + float (box.getWidth()) * (0.5f + (u - 0.5f) * frontWidth * s),
                 float (box.getY()) + float (box.getHeight()) * (horizon + (frontY - horizon) * s - lift * z * s) };
    }
    float liftPerDb (double level) const noexcept
    {
        return lift * float (box.getHeight()) * depthScale (level) / float (rangeDb);
    }
    Dot project (const ObservedPoint& p) const noexcept
    {
        const auto& step = p.selection.segments[p.selection.focus];
        return project (step.hz, step.peakDbfs, p.delta);
    }
};
void fillTerrainMesh (juce::Graphics& g, Box chart, std::vector<terrain_surface::Cell> mesh)
{
    if (mesh.empty() || chart.isEmpty()) return;
    const auto physical = g.getInternalContext().getPhysicalPixelScaleFactor();
    const auto scale = std::isfinite (physical) ? juce::jlimit (1.f, 2.f, physical) : 1.f;
    const auto width = int (std::ceil (chart.getWidth() * scale));
    const auto height = int (std::ceil (chart.getHeight() * scale));
    for (auto& cell : mesh)
        for (auto& point : cell)
        {
            point.x = (point.x - chart.getX()) * width / chart.getWidth();
            point.y = (point.y - chart.getY()) * height / chart.getHeight();
        }
    // Exact display geometry is enough to reuse the image: no measurement data,
    // hit IDs or hover state is cached. Never resample when moving just a marker.
    struct Layer
    {
        std::vector<terrain_surface::Cell> cells;
        juce::Image image;
    };
    const auto last = kept_art::memo<Layer> (kept_art::Item::autoTerrain);
    if (last->image.getWidth() != width || last->image.getHeight() != height || last->cells != mesh)
    {
        juce::Image layer (juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
        {
            juce::Image::BitmapData pixels (layer, juce::Image::BitmapData::readWrite);
            const juce::Colour shadow { 0xff171715 };
            terrain_surface::rasteriseAntialiased (mesh, width, height, [&] (int x, int y, float light, float coverage) {
                pixels.setPixelColour (x, y, shadow.interpolatedWith (cyan, light).withAlpha (coverage));
            });
        }
        *last = { std::move (mesh), std::move (layer) };
    }
    const juce::Graphics::ScopedSaveState restore (g);
    g.setOpacity (1.f);
    g.drawImage (last->image, chart.toFloat());
}

void terrainMark (juce::Graphics& g, const AutoSnapshot& a, const Terrain& plane, PointId id, bool chosen)
{
    const auto* point = a.lookup (id);
    if (point == nullptr || ! Terrain::visible (*point, a)) return;
    const auto p = plane.project (*point);
    if (point->varying)
    {
        const auto& step = point->selection.segments[point->selection.focus];
        line (g, plane.project (step.hz, step.peakDbfs, point->low),
                 plane.project (step.hz, step.peakDbfs, point->high), cyan.withAlpha (0.65f), 1.4f);
    }
    const auto r = chosen ? 4.2f : 3.2f;
    g.setColour (cyan);
    g.drawEllipse (p.x - r, p.y - r, 2 * r, 2 * r, chosen ? 1.2f : 0.85f);
    if (chosen) g.fillEllipse (p.x - 1.1f, p.y - 1.1f, 2.2f, 2.2f);
}
#include "AutoTerrainLargestChangePaint.h"
void terrain (juce::Graphics& g, const presentation::Context& c, const AutoSnapshot& a,
              Box chart, bool compact, PointId selected, std::optional<current_item::Tone> current)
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
    // Perspective tightens the rows towards the back. Select one dB step
    // for the whole axis instead of dropping individual labels as they collide.
    const auto labelStep = [&] {
        constexpr float labelHeight = 18.f;
        for (const int stride : { 12, 24, 36, 60 })
        {
            auto room = true;
            for (int level = 0; level - stride >= -60; level -= stride)
                room = room && axis (20, level).y - axis (20, level - stride).y >= labelHeight;
            if (room) return stride;
        }
        return 60;
    }();
    for (int level = 0; level >= -60; level -= 12)
    {
        const auto left = axis (20, level);
        line (g, left, axis (20000, level), grid.withAlpha (0.52f), 0.65f);
        if (compact || level % labelStep != 0) continue;
        faceLabel (g, c, number (level, 0), { int (left.x) - 41, int (left.y) - 9, 35, 18 },
               muted, 13, juce::Justification::centredRight);
    }
    for (const int hz : { 20, 100, 1000, 10000, 20000 })
    {
        const auto bottom = axis (hz, 0);
        line (g, axis (hz, -60), bottom, grid.withAlpha (0.50f), 0.65f);
        if (! compact)
            faceLabel (g, c, hz < 1000 ? juce::String (hz) : juce::String (hz / 1000) + "k",
                   { int (bottom.x) - 16, int (bottom.y) + 2, 32, 18 }, muted, 13, juce::Justification::centred);
    }
    if (compact)
    {
        // Outline both ranges outside the projection; no shrunken or overlapping ticks.
        auto baseLine = Box { chart.getX() - 4, chart.getBottom() + 2, chart.getWidth() + 8, 13 };
        faceLabel (g, c, juce::String::fromUTF8 (u8"20–20k Hz"), baseLine.removeFromLeft (55), muted, 12);
        faceLabel (g, c, juce::String::fromUTF8 (u8"−60…0 dBFS"), baseLine, muted, 12, juce::Justification::centredRight);
        faceLabel (g, c, juce::String::fromUTF8 (u8"|Δ| ") + juce::String (plane.rangeDb) + " dB",
               { chart.getRight() - 55, chart.getY() - 15, 59, 13 }, cyan, 12, juce::Justification::centredRight);
    }
    else
    {
        faceLabel (g, c, "dBFS", { chart.getX() - 34, chart.getY(), 55, 20 }, muted, 13);
        faceLabel (g, c, "Hz", { chart.getRight() + 8, chart.getBottom() - 38, 30, 20 }, muted, 13);
        faceLabel (g, c, juce::String::fromUTF8 (u8"|Δ|  ") + juce::String (plane.rangeDb) + " dB",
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
        faceLabel (g, c, juce::String (plane.rangeDb), { x + 9, top - 5, 26, 14 }, cyan, 12);
        faceLabel (g, c, "0", { x + 9, top + 80, 26, 14 }, muted, 12);
    }
    bool hasHoles = false, hasVariation = false;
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
        // Holes remain unpainted. A single key below explains the gap without
        // scattering diamonds across the reference plane.
        hasHoles |= holes[y][x];
    }
    if (hasHoles)
    {
        drawHole ({ float (chart.getX()) + (compact ? 0.f : 52.f), float (chart.getY()) - (compact ? 8.f : 6.f) });
        faceLabel (g, c, i18n::tr (compact ? "Gap" : "Gaps: unmeasured"),
               compact ? Box { chart.getX() + 6, chart.getY() - 15, chart.getWidth() - 61, 13 }
                       : Box { chart.getX() + 61, chart.getY() - 15, 114, 18 }, muted, compact ? 12.f : 13.f);
    }
    // Reuse the exact same projection only within this paint. Dense cells
    // ask for both endpoints many times; sparse charts keep the direct path.
    // Keep the dense store off the plug-in/fixture stack and outside any audio path.
    constexpr std::size_t latticeColumns = 61;
    std::vector<Dot> projection;
    if (a.points.size() >= 64)
    {
        projection.resize (lattice.size() * latticeColumns);
        for (std::size_t y = 0; y < lattice.size(); ++y)
            for (std::size_t x = 0; x < lattice[y].size(); ++x)
                if (lattice[y][x] != nullptr)
                    projection[y * latticeColumns + x] = plane.project (*lattice[y][x]);
    }
    const auto observedPlot = [&] (std::size_t y, std::size_t x)
    {
        return projection.empty() ? plane.project (*lattice[y][x])
                                  : projection[y * latticeColumns + x];
    };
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
    // Only complete stable frequency rows get curvature. Do not infer anchors
    // or slope in a missing, varying, or interrupted part of a row.
    using TerrainLatticeRow = std::array<double, 61>;
    std::array<TerrainLatticeRow, 41> tangents;
    const auto heightDb = [&] (const ObservedPoint& p) {
        return std::min (double (plane.rangeDb), std::abs (p.delta));
    };
    for (std::size_t y = 0; y < lattice.size(); ++y)
    {
        auto& t = tangents[y];
        t.fill (std::numeric_limits<double>::quiet_NaN());
        std::array<std::size_t, 61> indices {};
        std::size_t n = 0;
        double xPrev = -std::numeric_limits<double>::infinity();
        bool complete = true;
        for (std::size_t x = 0; x < lattice[y].size(); ++x)
        {
            const auto* p = lattice[y][x];
            if (holes[y][x] || (p && p->varying)) { complete = false; break; }
            if (! p) continue;
            const auto px = observedPlot (y, x).x;
            if (px <= xPrev || (n > 0 && x - indices[n - 1] > 2)) { complete = false; break; }
            xPrev = px;
            indices[n++] = x;
        }
        if (! complete || n < 3 || indices[0] != 0 || indices[n - 1] != 60) continue;
        const auto slope = [&] (std::size_t i, std::size_t j) {
            const auto& a = *lattice[y][indices[i]];
            const auto& b = *lattice[y][indices[j]];
            return (heightDb (b) - heightDb (a)) / (observedPlot (y, indices[j]).x - observedPlot (y, indices[i]).x);
        };
        t[indices[0]] = t[indices[n - 1]] = 0.;
        for (std::size_t i = 1; i + 1 < n; ++i)
            t[indices[i]] = terrain_surface::limitedTangent (slope (i - 1, i), slope (i, i + 1));
    }

    const auto shade = [&] (double height, std::size_t row) {
        const auto h = float (height / plane.rangeDb);
        const float depth = float (row) / 40.f;
        const float face = juce::jmax (0.f, (depth - 0.68f) / 0.32f);
        return juce::jmin (1.f, 0.025f + depth * 0.07f + h * 0.61f + face * face * 0.68f);
    };
    const auto rowPoint = [&] (std::size_t y, std::size_t x0, std::size_t x1, double t) {
        const auto& from = *lattice[y][x0];
        const auto& to = *lattice[y][x1];
        const auto a = observedPlot (y, x0);
        const auto b = observedPlot (y, x1);
        const auto z0 = heightDb (from), z1 = heightDb (to);
        auto p = terrain_surface::between ({ a.x, a.y, shade (z0, y) },
                                           { b.x, b.y, shade (z1, y) }, t);
        if (t == 0. || t == 1. || ! std::isfinite (tangents[y][x0]) || ! std::isfinite (tangents[y][x1]))
            return p;
        const auto span = double (b.x) - a.x;
        const auto z = terrain_surface::monotoneHeight (z0, z1, tangents[y][x0] * span, tangents[y][x1] * span, t);
        // One frequency row has one depth, so its height scale is constant along the row.
        p.y += float (z0 + (z1 - z0) * t - z) * plane.liftPerDb (from.selection.segments[from.selection.focus].peakDbfs);
        p.light = shade (z, y);
        return p;
    };
    std::vector<terrain_surface::Cell> surfaceCells;
    juce::Path varyingFloor, ridge;
    std::optional<Dot> ridgeEnd;
    for (std::size_t y = 0; y < lattice.size(); ++y)
        for (std::size_t x = 0; x < lattice[y].size(); ++x)
        {
            const auto* p = lattice[y][x];
            if (p == nullptr) continue;
            const auto pos = observedPlot (y, x);
            hasVariation |= p->varying;
            const auto different = [&] (const ObservedPoint* q) { return q->varying != p->varying; };
            const auto nearest = [&] (std::size_t dx, std::size_t dy) -> std::size_t {
                for (std::size_t k = 1; k <= 4 && dx * k <= x && dy * k <= y; ++k)
                {
                    if (holes[y - k * dy][x - k * dx]) break;
                    const auto* q = lattice[y - k * dy][x - k * dx];
                    if (q != nullptr) return different (q) ? 0 : k;
                    if ((dx && (x - k) % 2 == 0) || (dy && (y - k) % 4 == 0)) break;
                }
                return 0;
            };
            const auto dx = nearest (1, 0), dy = nearest (0, 1);
            bool blocked = false;
            if (dx && dy)
                for (auto v = y - dy; v <= y; ++v)
                    for (auto u = x - dx; u <= x; ++u)
                        blocked |= holes[v][u] || (lattice[v][u] && different (lattice[v][u]));
            if (dx && dy && ! blocked && lattice[y - dy][x - dx] && ! different (lattice[y - dy][x - dx]))
            {
                if (! p->varying)
                {
                    const auto top = y - dy, left = x - dx;
                    const auto rounded = [&] (std::size_t row) {
                        return std::isfinite (tangents[row][left]) && std::isfinite (tangents[row][x]);
                    };
                    const auto n = rounded (top) || rounded (y) ? 4 : 1;
                    for (int i = 0; i < n; ++i)
                    {
                        const double a0 = double (i) / n, a1 = double (i + 1) / n;
                        surfaceCells.push_back ({ rowPoint (top, left, x, a0), rowPoint (top, left, x, a1),
                                                  rowPoint (y, left, x, a0), rowPoint (y, left, x, a1) });
                    }
                }
                else
                {
                    // A key on the reference floor, not a surface or a range value.
                    const auto floorAt = [&] (const ObservedPoint& v) {
                        const auto& step = v.selection.segments[v.selection.focus];
                        return axis (step.hz, step.peakDbfs);
                    };
                    varyingFloor.startNewSubPath (floorAt (*lattice[y - dy][x - dx]));
                    varyingFloor.lineTo (floorAt (*lattice[y - dy][x]));
                    varyingFloor.lineTo (floorAt (*p));
                    varyingFloor.lineTo (floorAt (*lattice[y][x - dx]));
                    varyingFloor.closeSubPath();
                }
            }
            if (! p->varying && dx && y == ridgeRow)
            {
                const auto left = observedPlot (y, x - dx);
                if (! ridgeEnd || ! (*ridgeEnd == left)) ridge.startNewSubPath (left);
                // 稜線は面と同じ曲線（rowPoint）の上を通す。
                for (int k = 1; k < 8; ++k)
                {
                    const auto on = rowPoint (y, x - dx, x, k / 8.);
                    ridge.lineTo (float (on.x), float (on.y));
                }
                ridge.lineTo (pos);
                ridgeEnd = pos;
            }
        }
    if (hasVariation)
    {
        const auto tint = juce::Colour { 0xffbda078 };
        g.setColour (tint.withAlpha (0.23f));
        g.fillPath (varyingFloor);
        const auto labelX = chart.getX() + (hasHoles ? (compact ? 56 : 173) : (compact ? 4 : 61));
        const auto labelWidth = juce::jmin (110, chart.getRight() - labelX - (compact ? 51 : 70));
        if (labelWidth > 24)
            faceLabel (g, c, i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"変動")
                                                                  : juce::String ("Varying"),
                   { labelX, chart.getY() - 15, labelWidth, 18 }, tint, compact ? 12.f : 13.f);
    }
    fillTerrainMesh (g, chart, std::move (surfaceCells));
    const auto stroke = [&] (juce::Colour ink, float width) {
        g.setColour (ink);
        g.strokePath (ridge, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    stroke (cyan.withAlpha (0.065f), 11.f);
    stroke (cyan.withAlpha (0.17f), 5.f);
    stroke (cyan, 1.65f);
    if (const auto* peak = auto_terrain_change::largest<ObservedPoint> (lattice); peak && a.stage == SessionStage::complete && a.autoObservedRun == a.run)
        largestTerrainChange (g, c, plane, *peak, chart);
    if (current) current_item::paintTerrainCue (g, chart, plane.project (current->programHz, current->stimulusCentiDbfs / 100., 0.));
    terrainMark (g, a, plane, selected, true);
}
}
}
