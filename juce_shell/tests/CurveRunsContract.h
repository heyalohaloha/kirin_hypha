#pragma once

#include "../src/HyphaCurveRuns.h"
#include "../src/HyphaReferenceChartReading.h"

#include <cmath>
#include <limits>

// 測った値の線（HyphaCurveRuns）：点を必ず通る・隣の 2 点の外へ出ない・欠けた所で切れる。
namespace hypha::tests
{
template <typename Require>
void verifyCurveRuns (Require require)
{
    const auto check = [&] (bool ok, const char* what) { require (ok, what, __LINE__); };
    using Points = std::vector<juce::Point<float>>;
    const auto within = [] (float value, float a, float b)
    { return value >= std::min (a, b) - 0.05f && value <= std::max (a, b) + 0.05f; };
    // path の細かい点が、点の列の隣り合う 2 点の間（x も y も）にあり、全部の点を通ること。
    const auto follows = [&] (const juce::Path& path, const Points& points, const char* what)
    {
        std::vector<bool> passed (points.size(), false);
        bool inside = true;
        juce::PathFlatteningIterator it (path, {}, 0.01f);
        while (it.next())
            for (std::size_t i = 0; i < points.size(); ++i)
            {
                if (points[i].getDistanceFrom ({ it.x1, it.y1 }) < 0.05f) passed[i] = true;
                if (points[i].getDistanceFrom ({ it.x2, it.y2 }) < 0.05f) passed[i] = true;
                if (i + 1 < points.size() && it.x2 > points[i].x + 0.01f && it.x2 < points[i + 1].x - 0.01f)
                    inside &= within (it.y2, points[i].y, points[i + 1].y);
            }
        for (const bool one : passed) check (one, what);
        check (inside, what);
    };
    // 帯域・時間の形：狭い山、平らな所、急な段、幅の不揃い。
    const Points jagged { { 0, 50 }, { 2, 10 }, { 4, 90 }, { 6, 90 }, { 8, 30 }, { 9, 31 }, { 30, 80 }, { 31, 5 } };
    follows (curve_runs::through (jagged), jagged, "a curve passes its points and stays between neighbours");

    curve_runs::Trace trace;
    const Points before { { 0, 40 }, { 10, 10 }, { 20, 60 } }, after { { 40, 20 }, { 50, 70 } };
    for (const auto& p : before) trace.add (p);
    trace.add ({ 30, std::numeric_limits<float>::quiet_NaN() }); // 値の無い所は切る
    for (const auto& p : after) trace.add (p);
    const auto broken = trace.path();
    bool bridged = false;
    int starts = 0;
    juce::PathFlatteningIterator it (broken, {}, 0.01f);
    while (it.next())
        bridged |= it.x1 < 39.9f && it.x2 > 20.1f;
    for (juce::Path::Iterator e (broken); e.next();)
        starts += e.elementType == juce::Path::Iterator::startNewSubPath ? 1 : 0;
    check (! bridged && starts == 2, "a missing value breaks the line");

    // 帯：上の辺も下の辺（右から左）も同じ曲線で、点の外へ膨らまない。
    const Points high { { 0, 20 }, { 10, 5 }, { 20, 30 }, { 30, 28 } }, low { { 0, 60 }, { 10, 40 }, { 20, 90 }, { 30, 45 } };
    juce::Path band;
    curve_runs::addBand (band, high, low);
    // 上の辺と下の辺の細かい点は、その x の 2 点の高さの間にある（帯が点の外へ膨らまない）。
    const auto between = [&] (const Points& edge, float x, float y)
    {
        for (std::size_t i = 0; i + 1 < edge.size(); ++i)
            if (x >= edge[i].x - 0.01f && x <= edge[i + 1].x + 0.01f && within (y, edge[i].y, edge[i + 1].y)) return true;
        return false;
    };
    bool same = true;
    juce::PathFlatteningIterator sides (band, {}, 0.01f);
    while (sides.next())
        if (std::abs (sides.x2 - sides.x1) > 0.001f) // 両端の縦の辺は除く
            same &= between (high, sides.x2, sides.y2) || between (low, sides.x2, sides.y2);
    check (same, "a band does not swell past its points");
    for (const auto& p : high)
        check (band.intersectsLine ({ p.translated (0, -0.2f), p.translated (0, 0.2f) }, 0.01f), "the upper edge passes its points");
    for (const auto& p : low)
        check (band.intersectsLine ({ p.translated (0, -0.2f), p.translated (0, 0.2f) }, 0.01f), "the lower edge passes its points");

    // 指した所の数字は元の 2 点の間のまま、丸は描いた曲線の上。
    reference_ui::ReadCurve curve;
    curve.hz = { 100.0f, 200.0f, 400.0f, 800.0f };
    curve.level = { -30.0f, -10.0f, -12.0f, -40.0f };
    const auto yFor = [] (float level) { return -level * 4.0f; };
    Points drawnAt;
    for (std::size_t i = 0; i < curve.hz.size(); ++i)
        drawnAt.push_back ({ std::log (curve.hz[i]), yFor (curve.level[i]) });
    const auto read = reference_ui::readAt (curve, 282.84271f, yFor); // 200 と 400 の間の中央
    check (read && std::abs (read->level - -11.0f) < 0.01f, "the number stays between the two measured points");
    check (read && std::abs (read->y - monotone_curve::heightThrough (drawnAt, 1, 0.5f)) < 0.05f, "the mark sits on the drawn line");
}
}
