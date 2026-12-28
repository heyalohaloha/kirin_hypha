#pragma once
#include "MeasureLayout.h"
#include "../signal/ProductSpectralSeries.h"
#include "../signal/ProductStereoSeries.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// The main figure of a list whose level points are too few to form a surface
// (QUICK: three frequencies at three levels). It draws what was measured and
// nothing else: the sweep's response, and each tone at its own level.
namespace hypha::measure_face::response_hero
{
struct Reading { double hz {}, db {}; };
struct Tone
{
    double hz {}, level {}, db {};
    PointId origin;
    double low {}, high {};  // the same as db once the tone settled
    bool settled { true };
};
struct Figure
{
    std::vector<std::vector<Reading>> runs; // a missing frequency ends a run
    std::vector<Tone> tones;
    std::size_t measured {}, planned {}; // frequencies of the sweep
    bool everyToneSettled { true };
    bool leftOnly {};                    // a stereo list whose right side is not known to read the same
    double top { 3. }, bottom { -3. };   // dB at the edges of the plot

    bool empty() const noexcept { return runs.empty() && tones.empty(); }
    const Reading* largest() const noexcept
    {
        const Reading* found = nullptr;
        for (const auto& run : runs)
            for (const auto& r : run)
                if (! found || std::abs (r.db) > std::abs (found->db)) found = &r;
        return found;
    }
};
// What the levels did at one frequency: the quietest and loudest tone there.
struct LevelEffect { const Tone* quiet {}; const Tone* loud {}; double change {}; };
inline LevelEffect largestLevelEffect (const Figure& f) noexcept
{
    LevelEffect best;
    for (const auto& a : f.tones)
        for (const auto& b : f.tones)
            if (a.settled && b.settled && a.hz == b.hz && a.level < b.level && (! best.quiet || std::abs (b.db - a.db) > std::abs (best.change)
                || (std::abs (b.db - a.db) == std::abs (best.change) && b.level - a.level > best.loud->level - best.quiet->level)))
                best = { &a, &b, b.db - a.db };
    return best;
}
// QUICK has exactly three frequencies and three levels. Missing or duplicated
// points never support a claim about all levels.
inline bool completeToneGrid (const Figure& f) noexcept
{
    if (! f.everyToneSettled || f.tones.size() != 9) return false;
    for (const auto& a : f.tones)
    {
        if (! a.settled || ! std::isfinite (a.db) || ! std::isfinite (a.hz) || ! std::isfinite (a.level)) return false;
        std::size_t atFrequency = 0, atLevel = 0, duplicates = 0;
        for (const auto& b : f.tones)
        {
            if (a.hz == b.hz) ++atFrequency;
            if (a.level == b.level) ++atLevel;
            if (a.hz == b.hz && a.level == b.level) ++duplicates;
        }
        if (atFrequency != 3 || atLevel != 3 || duplicates != 1) return false;
    }
    return true;
}
inline int levelDirection (const Figure& f) noexcept
{
    if (! completeToneGrid (f)) return 0;
    bool up = false, down = false;
    for (const auto& a : f.tones)
        for (const auto& b : f.tones)
            if (a.hz == b.hz && a.level < b.level)
            {
                up |= b.db - a.db >= 0.05;
                down |= a.db - b.db >= 0.05;
            }
    return up == down ? 0 : up ? 1 : -1;
}
inline bool zeroAtEveryTone (const Figure& f) noexcept
{
    return completeToneGrid (f) && std::all_of (f.tones.begin(), f.tones.end(),
        [] (const auto& t) { return std::abs (t.db) < 0.05; });
}
// One gain at every level only with the entire settled QUICK grid.
inline bool sameAtEveryLevel (const Figure& f) noexcept
{
    if (! completeToneGrid (f)) return false;
    for (const auto& a : f.tones)
    {
        std::size_t others = 0;
        for (const auto& b : f.tones)
        {
            if (a.hz != b.hz || a.level == b.level) continue;
            ++others;
            if (std::abs (a.db - b.db) >= 0.05) return false;
        }
        if (others == 0) return false;
    }
    return true;
}
inline LevelEffect levelEffectToShow (const Figure& f) noexcept
{
    const auto best = largestLevelEffect (f);
    auto shown = best;
    const auto fromCentre = [] (double hz) { return std::abs (std::log2 (hz / 1000.)); };
    for (const auto& a : f.tones)
        for (const auto& b : f.tones)
            if (best.quiet && a.settled && b.settled && a.hz == b.hz && a.level == best.quiet->level && b.level == best.loud->level
                && std::abs (b.db - a.db - best.change) < 0.05 && fromCentre (a.hz) < fromCentre (shown.quiet->hz))
                shown = { &a, &b, b.db - a.db };
    return shown;
}
inline double niceEdge (double magnitude) noexcept
{
    for (const auto edge : { 3., 6., 9., 12., 18., 24., 36., 48., 60., 90., 120. })
        if (magnitude <= edge * 0.68) return edge; // room for the largest value beyond the curve
    return 180.;
}
inline bool isTone (const ObservedPoint& p, const AutoSnapshot& a)
{
    if (p.selection.origin.run != a.run || p.selection.family != "LEVEL x FREQ"
        || p.selection.focus >= p.selection.segments.size()) return false;
    const auto& step = p.selection.segments[p.selection.focus];
    return step.hz >= 20 && step.hz <= 22000 && step.peakDbfs >= -60 && step.peakDbfs <= 0;
}
// A list of three frequencies cannot form a surface. Every other list keeps its
// terrain, from its first point: the figure never changes its kind part-way.
inline constexpr int quickItems = 34;
inline bool applies (const AutoSnapshot& a) noexcept { return a.decided > 0 && a.decided <= quickItems; }

// Once the short list is over, the AMPLITUDE card names the tone whose gain is
// furthest from zero (the one nearest 1 kHz when several share it), not whichever
// tone happened to come last: the card and the figure then tell the same story.
inline void nameLargestTone (AutoSnapshot& a)
{
    if (! applies (a) || a.stage != SessionStage::complete) return;
    const auto row = std::find_if (a.rows.begin(), a.rows.end(), [] (const auto& r) { return r.title == "AMPLITUDE"; });
    if (row == a.rows.end() || ! row->state.isEmpty() || ! row->origin.valid()) return;
    const auto shown = std::find_if (a.points.begin(), a.points.end(), [&] (const auto& p) { return p.selection.origin == row->origin; });
    if (shown == a.points.end() || ! isTone (*shown, a)) return;
    const auto fromReference = [] (const ObservedPoint& p) { return std::abs (std::log2 (p.selection.segments[p.selection.focus].hz / 1000.)); };
    const ObservedPoint* best = nullptr;
    for (const auto& p : a.points)
        if (isTone (p, a) && p.selectable() && ! p.varying
            && (best == nullptr || std::abs (p.delta) > std::abs (best->delta) + 0.05
                || (std::abs (p.delta) > std::abs (best->delta) - 0.05 && fromReference (p) < fromReference (*best)))) best = &p;
    if (best == nullptr) return;
    row->origin = best->selection.origin;
    row->reading = display_number::fixedAscii (std::abs (best->delta) < 0.005 ? 0. : best->delta, 2) + " dB";
}

// The response and the levels are measured on the left. Left and right then have a sweep each: only when
// those two read the same wherever either has a value does a sentence about the left speak for both.
inline bool sidesAgree (const AutoSnapshot& a)
{
    for (const auto& left : a.points)
        for (const auto& right : a.points)
        {
            if (left.selection.recipeCode != 32 || ! signal_product::matrix_read::adjacent (left, right)) continue;
            int compared = 0;
            for (std::size_t i = 0; i < 31; ++i)
            {
                const auto &x = left.spectrum[i], &y = right.spectrum[i];
                const bool one = signal_product::spectral::has (x, 3), other = signal_product::spectral::has (y, 3);
                if (! one && ! other) continue;
                if (! one || ! other || x[1] != y[1] || ! (std::abs (x[2] - y[2]) < 0.05)) return false;
                ++compared;
            }
            return compared >= 30; // 44.1 kHz cannot read the last of the 31
        }
    return false;
}
// The sweep's response, at every frequency it planned; a missing one ends a run.
inline bool addSweep (Figure& out, const AutoSnapshot& a, const ObservedPoint& p)
{
    if (! out.runs.empty() || p.selection.recipeCode != 23 || p.selection.origin.run != a.run || ! p.selectable()) return false;
    SignalSnapshot sweep;
    sweep.selection = p.selection;
    signal_product::spectral::expose (a, sweep, p);
    // The sweep ends at 0.45 of the rate (19,845 Hz at 44.1 kHz). What lies above was never planned, so its
    // absence takes nothing from "every frequency measured"; one missing below it does.
    const auto reach = 0.45 * double (p.selection.sampleRate);
    // A point is read at the nearest line of the measurement: "20 Hz" may be 19.8, "20 kHz" 20,001.
    constexpr double first = 19., last = 20400.;
    for (const auto& line : sweep.results)
    {
        if (line.metric != Metric::responseDb || ! line.matches (p.selection) || ! line.supportsPlot()) continue;
        bool joined = false;
        for (const auto& bin : line.bins)
        {
            if (! (bin.x >= first && bin.x <= last && bin.x < reach)) continue;
            ++out.planned;
            const bool good = bin.coherent && bin.post && std::isfinite (*bin.post);
            if (good)
            {
                if (! joined) out.runs.emplace_back();
                out.runs.back().push_back ({ bin.x, *bin.post });
                ++out.measured;
            }
            joined = good;
        }
        break;
    }
    out.leftOnly = p.selection.measuredChannels == 2 && ! sidesAgree (a);
    return ! out.runs.empty();
}
inline Figure figure (const AutoSnapshot& a)
{
    Figure out;
    if (! applies (a)) return out;
    for (const auto& p : a.points)
    {
        if (isTone (p, a))
        {
            const auto& step = p.selection.segments[p.selection.focus];
            if (! p.selectable() || p.varying) out.everyToneSettled = false;
            if (! p.selectable()) continue;
            if (p.varying) out.tones.push_back ({ step.hz, step.peakDbfs, (p.low + p.high) / 2., p.selection.origin, p.low, p.high, false });
            else out.tones.push_back ({ step.hz, step.peakDbfs, p.delta, p.selection.origin, p.delta, p.delta, true });
            continue;
        }
        addSweep (out, a, p);
    }
    double high = 0., low = 0.;
    const auto include = [&] (double db) { high = std::max (high, db); low = std::min (low, db); };
    for (const auto& run : out.runs) for (const auto& r : run) include (r.db);
    for (const auto& t : out.tones) { include (t.low); include (t.high); }
    out.top = niceEdge (high);
    out.bottom = -niceEdge (-low);
    // The quiet side keeps a third of the busy side, so 0 dB never sits on an edge.
    out.top = std::max (out.top, -out.bottom / 3.);
    out.bottom = std::min (out.bottom, -out.top / 3.);
    return out;
}
struct Plane
{
    juce::Rectangle<float> plot;
    double top {}, bottom {};
    Dot at (double hz, double db) const noexcept
    {
        const auto u = std::log10 (juce::jlimit (20., 20000., hz) / 20.) / 3.;
        const auto v = (top - juce::jlimit (bottom, top, db)) / (top - bottom);
        return { plot.getX() + float (u) * plot.getWidth(), plot.getY() + float (v) * plot.getHeight() };
    }
};
// The panel's whole left side belongs to the figure; one line above it speaks.
inline Plane plane (const MeasureLayout& layout, const Figure& f) noexcept
{
    const auto compact = layout.compactInventory || layout.main.getWidth() < 420;
    auto box = layout.main.reduced (compact ? 6 : 12, compact ? 4 : 8);
    box.removeFromTop (compact ? 18 : 34);
    box.removeFromBottom (compact ? 14 : 20);
    box.removeFromLeft (compact ? 24 : 38);
    box.removeFromRight (compact ? 8 : 12); // half of the last frequency's name
    return { box.toFloat(), f.top, f.bottom };
}
inline std::optional<PointId> hit (const Plane& p, const Figure& f, Dot pos) noexcept
{
    float best = 9.f;
    std::optional<PointId> found;
    for (const auto& tone : f.tones)
        // The loudest tone is on top: at one gain for every level it answers.
        if (const auto d = p.at (tone.hz, tone.db).getDistanceFrom (pos); d <= best) { best = d; found = tone.origin; }
    return found;
}
// A cubic spline through every reading (its slope and curvature are continuous),
// with its tangents held so that it never leaves the range of its neighbours:
// the line shows no summit and no dip between two readings that were not there.
inline juce::Path smooth (const std::vector<Dot>& at)
{
    juce::Path path;
    if (at.size() < 2) return path;
    const auto n = at.size();
    std::vector<double> width (n - 1), slope (n - 1), tangent (n), diagonal (n, 1.), upper (n, 0.);
    for (std::size_t i = 0; i + 1 < n; ++i)
    {
        width[i] = juce::jmax (0.001, double (at[i + 1].x) - at[i].x);
        slope[i] = (double (at[i + 1].y) - at[i].y) / width[i];
    }
    tangent.front() = slope.front();
    tangent.back() = slope.back();
    for (std::size_t i = 1; i + 1 < n; ++i)
    {
        const auto lower = width[i] / diagonal[i - 1];
        diagonal[i] = 2. * (width[i - 1] + width[i]) - lower * upper[i - 1];
        upper[i] = width[i - 1];
        tangent[i] = 3. * (width[i] * slope[i - 1] + width[i - 1] * slope[i]) - lower * tangent[i - 1];
    }
    for (std::size_t i = n - 1; i-- > 1;)
        tangent[i] = (tangent[i] - upper[i] * tangent[i + 1]) / diagonal[i];
    for (std::size_t i = 1; i + 1 < n; ++i)
    {
        const auto steepest = 3. * juce::jmin (std::abs (slope[i - 1]), std::abs (slope[i]));
        if (slope[i - 1] * slope[i] <= 0. || tangent[i] * slope[i] <= 0.) tangent[i] = 0.;
        else tangent[i] = juce::jlimit (-steepest, steepest, tangent[i]);
    }
    path.startNewSubPath (at.front());
    for (std::size_t i = 0; i + 1 < n; ++i)
    {
        const auto third = (at[i + 1].x - at[i].x) / 3.f;
        path.cubicTo (at[i].x + third, at[i].y + float (tangent[i]) * third,
                      at[i + 1].x - third, at[i + 1].y - float (tangent[i + 1]) * third, at[i + 1].x, at[i + 1].y);
    }
    return path;
}
// Geometry for optional annotations only. The curve and point hit-test stay unchanged.
inline std::vector<juce::Rectangle<float>> annotationObstacles (const Plane& plane, const Figure& figure, PointId selected)
{
    std::vector<juce::Rectangle<float>> boxes;
    const auto segment = [&] (Dot a, Dot b, float margin) {
        const auto left = std::min (a.x, b.x), top = std::min (a.y, b.y);
        boxes.emplace_back (left - margin, top - margin,
                            std::abs (a.x - b.x) + 2.f * margin, std::abs (a.y - b.y) + 2.f * margin);
    };
    for (const auto& run : figure.runs)
    {
        std::vector<Dot> at;
        for (const auto& point : run) at.push_back (plane.at (point.hz, point.db));
        if (at.size() == 1) segment (at.front(), at.front(), 4.f);
        else if (at.size() > 1)
        {
            const auto curve = smooth (at);
            juce::PathFlatteningIterator walk (curve, {}, 0.5f);
            while (walk.next()) segment ({ walk.x1, walk.y1 }, { walk.x2, walk.y2 }, 7.f);
        }
    }
    for (const auto& tone : figure.tones)
    {
        const auto p = plane.at (tone.hz, tone.db);
        segment (p, p, tone.origin == selected ? 9.f : 6.f);
        if (! tone.settled) segment (plane.at (tone.hz, tone.low), plane.at (tone.hz, tone.high), 4.f);
    }
    return boxes;
}
inline std::optional<Box> safeAnnotation (juce::Rectangle<float> plot, Dot preferred, int width, int height,
                                         const std::vector<juce::Rectangle<float>>& occupied)
{
    const int minX = int (std::ceil (plot.getX())) + 4, maxX = int (std::floor (plot.getRight())) - width;
    const int minY = int (std::ceil (plot.getY())), maxY = int (std::floor (plot.getBottom())) - height;
    if (width <= 0 || height <= 0 || minX > maxX || minY > maxY) return {};
    const std::array<Dot, 8> offsets {{ {0,0}, {float (-width-28),0}, {0,-30}, {0,30},
        {float (-width-28),-30}, {float (-width-28),30}, {0,-60}, {0,60} }};
    for (const auto& d : offsets)
    {
        const Box b { juce::jlimit (minX, maxX, juce::roundToInt (preferred.x + d.x)),
                      juce::jlimit (minY, maxY, juce::roundToInt (preferred.y + d.y)), width, height };
        if (std::none_of (occupied.begin(), occupied.end(), [&] (const auto& ink) { return b.toFloat().intersects (ink); }))
            return b;
    }
    return {}; // no optional text over measured data
}
}
