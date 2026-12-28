#pragma once

#include "HyphaMonotoneCurve.h"

// 測った値の線を、点の高さを変えず、隣の 2 点の外へ出ない曲線（HyphaMonotoneCurve）で引く。
// 欠けた所は gap() で切り、つながない。値の読み取りは呼ぶ側の元の点のまま。
namespace hypha::curve_runs
{
class Trace
{
public:
    void add (juce::Point<float> point)
    {
        if (std::isfinite (point.x) && std::isfinite (point.y)) run.push_back (point);
        else gap();
    }
    void gap()
    {
        if (run.empty()) return;
        made.startNewSubPath (run.front());
        monotone_curve::appendThrough (made, run);
        run.clear();
    }
    const juce::Path& path() { gap(); return made; }

private:
    std::vector<juce::Point<float>> run;
    juce::Path made;
};

inline juce::Path through (const std::vector<juce::Point<float>>& points)
{
    Trace trace;
    for (const auto& point : points) trace.add (point);
    return trace.path();
}

// 上の線と下の線で挟む帯。2 本とも線と同じ曲線で、左から右の順に渡す。
inline void addBand (juce::Path& path, const std::vector<juce::Point<float>>& upper,
                     std::vector<juce::Point<float>> lower)
{
    if (upper.empty() || lower.empty()) return;
    std::reverse (lower.begin(), lower.end());
    path.startNewSubPath (upper.front());
    monotone_curve::appendThrough (path, upper);
    path.lineTo (lower.front());
    monotone_curve::appendThrough (path, lower);
    path.closeSubPath();
}
}
