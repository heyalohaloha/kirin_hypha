// Included by HyphaMeasurePainter.cpp. Conversion is for display only.
#include "MeasureLayout.h"
namespace hypha::measure_face
{
namespace plot
{
struct FrequencyScale
{
    Box axes;
    double absolute { 0. }, change { 0. };
    float x (double hz) const
    {
        return float (axes.getX()) + float (std::log10 (hz / 20.) / 3.) * float (axes.getWidth());
    }
    float y (double value, double extent) const
    {
        return float (axes.getCentreY()) - float (value / extent) * float (axes.getHeight() / 2);
    }
};
bool inRange (const SampleBin& p)
{
    return p.coherent && p.missingReason.isEmpty() && std::isfinite (p.x) && p.x >= 20. && p.x <= 20000.;
}
bool validValue (const std::optional<double>& v)
{
    return v && std::isfinite (*v) && std::abs (*v) < 1.e12;
}
void frequencyCurve (juce::Graphics& g, const presentation::Context& c,
                     const ResultSeries& series, Box area, double sharedAbs = 0., double sharedDelta = 0.)
{
    surface (g, area);
    FrequencyScale scale { area.reduced (60, 25) };
    if (scale.axes.getWidth() < 150 || scale.axes.getHeight() < 60) return;
    const auto unit = series.metric == Metric::phaseRad ? 180. / juce::MathConstants<double>::pi : 1.;
    for (const auto& p : series.bins)
    {
        if (! inRange (p)) continue;
        for (const auto& v : { p.pre, p.post })
            if (validValue (v)) scale.absolute = std::max (scale.absolute, std::abs (*v * unit));
        if (validValue (p.delta)) scale.change = std::max (scale.change, std::abs (*p.delta * unit));
        if (validValue (p.low) && validValue (p.high) && *p.low <= *p.high)
            scale.change = std::max ({ scale.change, std::abs (*p.low * unit), std::abs (*p.high * unit) });
    }
    scale.absolute = std::max (0.01, scale.absolute * 1.12);
    scale.change = std::max (0.01, scale.change * 1.12);
    if (sharedAbs > 0.) scale.absolute = sharedAbs;
    if (sharedDelta > 0.) scale.change = sharedDelta;
    const auto box = scale.axes;
    for (int i = -2; i <= 2; ++i)
    {
        const auto y = scale.y (0.5 * i, 1.);
        line (g, { float (box.getX()), y }, { float (box.getRight()), y }, i == 0 ? muted : grid);
        label (g, c, number (0.5 * i * scale.absolute, 2), { area.getX(), int (y) - 9, 55, 18 },
               muted, 12, juce::Justification::centredRight);
        label (g, c, number (0.5 * i * scale.change, 2), { box.getRight() + 5, int (y) - 9, 55, 18 }, cyan, 12);
    }
    for (const auto hz : { 20, 100, 1000, 10000, 20000 })
    {
        const auto x = scale.x (hz);
        line (g, { x, float (box.getY()) }, { x, float (box.getBottom()) }, grid);
        const auto name = hz < 1000 ? juce::String (hz) : juce::String (hz / 1000) + (hz == 20000 ? "k Hz" : "k");
        label (g, c, name, { int (x) - 24, box.getBottom() + 3, 48, 19 }, muted, 12, juce::Justification::centred);
    }
    const auto draw = [&] (auto member, double extent, juce::Colour ink, float thickness, bool fill) {
        std::optional<Dot> last;
        const auto baseline = scale.y (0., extent);
        for (const auto& p : series.bins)
        {
            const auto& v = p.*member;
            if (! inRange (p) || ! validValue (v)) { last.reset(); continue; }
            Dot here { scale.x (p.x), scale.y (*v * unit, extent) };
            if (fill && validValue (p.low) && validValue (p.high) && *p.low <= *p.high)
                line (g, { here.x, scale.y (*p.low * unit, extent) }, { here.x, scale.y (*p.high * unit, extent) },
                      cyan.withAlpha (0.42f), 3.f);
            if (last && last->x < here.x)
            {
                if (fill)
                {
                    juce::Path under;
                    under.startNewSubPath (last->x, baseline);
                    under.lineTo (*last); under.lineTo (here); under.lineTo (here.x, baseline);
                    under.closeSubPath();
                    g.setColour (ink.withAlpha (0.23f)); g.fillPath (under);
                }
                line (g, *last, here, ink, thickness);
            }
            else { g.setColour (ink); g.fillEllipse (here.x - 1, here.y - 1, 2.f, 2.f); }
            last = here;
        }
    };
    draw (&SampleBin::delta, scale.change, cyan, 1.4f, true);
    draw (&SampleBin::pre, scale.absolute, pre, 1.25f, false);
    draw (&SampleBin::post, scale.absolute, gold, 2.f, false);
}
}
bool paintSeries (juce::Graphics& g, const presentation::Context& c, const SignalSnapshot& snap,
                  const MeasureLayout& layout)
{
    using namespace plot;
    if (snap.viewingPlan || snap.results.empty()) return false;
    const auto& s = snap.results.front();
    if (! s.matches (snap.selection) || s.metric != Metric::phaseRad || s.unit != "rad") return false;
    auto head = layout.header;
    if (snap.phaseComparison)
    {
        if (! snap.hasPhasePair())
        {
            label (g, c, "A/B    —", head, muted, 16);
            return true;
        }
        label (g, c, juce::String::fromUTF8 (u8"PHASE  ·  A/B  ·  °"), head.removeFromLeft (180), gold, 16);
        label (g, c, juce::String::fromUTF8 (u8"Δ  POST − PRE"), head.removeFromRight (layout.rail.getWidth()), cyan, 14);
        label (g, c, s.reference + "  " + s.band, head, muted, 13, juce::Justification::centred);
        // Compare the two chains on the same pair of axes, even if one has missing bins.
        double sharedAbs = 0.01, sharedDelta = 0.01;
        constexpr double paddedDegrees = 1.12 * 180. / juce::MathConstants<double>::pi;
        for (const auto& chain : snap.results)
            for (const auto& bin : chain.bins)
            {
                if (! inRange (bin)) continue;
                for (const auto& v : { bin.pre, bin.post })
                    if (validValue (v)) sharedAbs = std::max (sharedAbs, std::abs (*v) * paddedDegrees);
                for (const auto& v : { bin.delta, bin.low, bin.high })
                    if (validValue (v)) sharedDelta = std::max (sharedDelta, std::abs (*v) * paddedDegrees);
            }
        auto charts = layout.main;
        for (int i = 0; i < 2; ++i)
        {
            const auto& chain = snap.results[std::size_t (i)];
            const auto& focus = chain.bins[chain.focus];
            const juce::String tag (i == 0 ? "A" : "B");
            auto chart = charts.removeFromTop (layout.main.getHeight() / 2).reduced (0, 1);
            label (g, c, tag, chart.removeFromLeft (18), gold, 16);
            frequencyCurve (g, c, chain, chart, sharedAbs, sharedDelta);
            const auto degrees = [&] (const std::optional<double>& value) {
                return inRange (focus) && validValue (value)
                    ? number (*value * (180. / juce::MathConstants<double>::pi), 2) + juce::String::fromUTF8 (u8" °")
                    : juce::String::fromUTF8 (u8"—");
            };
            card (g, c, layout.row (i * 3, 6), tag + "   PRE", degrees (focus.pre));
            card (g, c, layout.row (i * 3 + 1, 6), tag + "   POST", degrees (focus.post));
            card (g, c, layout.row (i * 3 + 2, 6), tag + juce::String::fromUTF8 (u8"   Δ"), degrees (focus.delta));
            label (g, c, tag + "   " + (inRange (focus) ? number (focus.x) + " Hz" : focus.missingReason),
                   layout.controls.withTrimmedLeft (i * 210).withWidth (200), muted, 14);
        }
        return true;
    }
    label (g, c, juce::String::fromUTF8 (u8"PHASE  ·  °"), head.removeFromLeft (140), gold, 16);
    label (g, c, juce::String::fromUTF8 (u8"Δ  ·  °"), head.removeFromRight (layout.rail.getWidth()), cyan, 14);
    label (g, c, s.reference + "  " + s.band, head, muted, 13, juce::Justification::centred);
    frequencyCurve (g, c, s, layout.main);
    const auto& p = s.bins[s.focus];
    const auto read = [&] (const std::optional<double>& v) {
        if (! inRange (p) || ! validValue (v)) return juce::String::fromUTF8 (u8"—");
        return number (*v * (180. / juce::MathConstants<double>::pi), 3) + juce::String::fromUTF8 (u8" °");
    };
    card (g, c, layout.row (0, 3), "PRE", read (p.pre));
    card (g, c, layout.row (1, 3), "POST", read (p.post));
    card (g, c, layout.row (2, 3), juce::String::fromUTF8 (u8"Δ  POST − PRE"), read (p.delta));
    auto foot = layout.controls;
    label (g, c, "PRE", foot.removeFromLeft (80), pre, 14);
    label (g, c, "POST", foot.removeFromLeft (80), gold, 14);
    label (g, c, juce::String::fromUTF8 (u8"Δ"), foot.removeFromLeft (60), cyan, 14);
    label (g, c, inRange (p) ? number (p.x) + " Hz" : p.missingReason, foot, muted, 14);
    return true;
}
}
