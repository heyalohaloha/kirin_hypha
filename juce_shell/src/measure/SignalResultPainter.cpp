// Included by HyphaMeasurePainter.cpp. Conversion is for display only.
#include "MeasureLayout.h"
namespace hypha::measure_face {
namespace plot {
struct FrequencyScale
{
    Box axes;
    double absolute { 0. }, change { 0. };
    bool linear {};
    double first {}, last {};
    float x (double hz) const
    {
        const double fraction = linear ? (hz - first) / (last - first) : std::log10 (hz / 20.) / 3.;
        return float (axes.getX()) + float (fraction) * float (axes.getWidth());
    }
    float y (double value, double extent) const
    { return float (axes.getCentreY()) - float (value / extent) * float (axes.getHeight() / 2); }
};
bool inRange (const SampleBin& p, bool linear = false)
{
    return p.coherent && p.missingReason.isEmpty() && std::isfinite (p.x) && (linear ? std::abs (p.x) <= 1.e8 : p.x >= 20. && p.x <= 20000.);
}
bool validValue (const std::optional<double>& v)
{ return v && std::isfinite (*v) && std::abs (*v) < 1.e12; }
double tickExtent (double peak)
{
    const double target = std::max (1.e-6, peak * 1.04 / 3.);
    const double decade = std::pow (10., std::floor (std::log10 (target)));
    for (double n : { 1., 1.5, 2., 2.5, 3., 4., 5., 6., 8., 10. })
        if (n * decade >= target) return 3. * n * decade;
    return 30. * decade;
}
bool hasMeasuredDelta (const ResultSeries& s)
{
    return std::any_of (s.bins.begin(), s.bins.end(), [] (const SampleBin& p) {
        return p.coherent && p.missingReason.isEmpty() && std::isfinite (p.x) && validValue (p.delta);
    });
}
// Close each measured run separately. Fade only the wash inside a valid edge.
template <typename Position>
void deltaWash (juce::Graphics& g, const ResultSeries& s, float zero, Position point)
{
    for (std::size_t n = 0; n < s.bins.size();)
    {
        const auto start = n;
        const auto first = point (s.bins[n++]);
        if (! first) continue;
        juce::Path area;
        area.startNewSubPath (first->x, zero); area.lineTo (*first);
        float right = first->x;
        while (n < s.bins.size())
        {
            const auto next = point (s.bins[n]);
            if (! next || next->x <= right) break;
            area.lineTo (*next); right = next->x; ++n;
        }
        if (right <= first->x) continue;
        area.lineTo (right, zero); area.closeSubPath();
        const auto ink = cyan.withAlpha (0.22f);
        juce::ColourGradient wash (start ? ink.withAlpha (0.f) : ink, first->x, zero,
                                    n < s.bins.size() ? ink.withAlpha (0.f) : ink, right, zero, false);
        const double edge = std::min (0.45, 24. / (right - first->x));
        wash.addColour (edge, ink); wash.addColour (1. - edge, ink);
        g.setGradientFill (wash); g.fillPath (area);
    }
}
// Shared by discrete IMD and harmonic axes only. Keep the former 0.1 Hz
// resolution even in kHz; never strip a significant zero from an integer.
juce::String stemHz (double hz)
{
    const auto tenths = std::llround (hz * 10.);
    if (! tenths) return "<0.1";
    const bool kilo = tenths >= 10000;
    auto text = number (double (tenths) / (kilo ? 10000. : 10.), kilo ? 4 : 1);
    if (text.containsChar ('.')) text = text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    return kilo ? text + "k" : text;
}
void frequencyCurve (juce::Graphics& g, const presentation::Context& c,
                     const ResultSeries& series, Box area, double sharedAbs = 0., double sharedDelta = 0.)
{
    surface (g, area);
    const bool isStatic = series.metric == Metric::staticDb;
    FrequencyScale scale { area.withTrimmedBottom (isStatic ? 19 : 0).reduced (60, 25) };
    if (scale.axes.getWidth() < 150 || scale.axes.getHeight() < 60) return;
    if (isStatic) {
        label (g, c, i18n::tr (juce::String::fromUTF8 (u8"INPUT · dBFS")), area.removeFromBottom (19), muted, 12, juce::Justification::centred);
        label (g, c, i18n::tr (juce::String::fromUTF8 (u8"OUTPUT · dBFS")), area.withHeight (16).reduced (5, 0), gold, 12, juce::Justification::centredRight);
    }
    const bool harmonic = series.metric == Metric::harmonicDbc;
    const bool stems = series.metric == Metric::imdDbc || (harmonic && series.band == "HARMONICS");
    const bool level = isStatic || series.metric == Metric::envelopeDb || stems || harmonic;
    scale.linear = series.metric == Metric::impulse || (level && ! stems && ! harmonic);
    if (scale.linear)
    {
        scale.first = 1.e9; scale.last = -1.e9;
        for (const auto& bin : series.bins)
            if (std::isfinite (bin.x) && std::abs (bin.x) <= 1.e8)
            {
                scale.first = std::min (scale.first, bin.x);
                scale.last = std::max (scale.last, bin.x);
            }
        if (scale.last < scale.first) return;
        if (scale.last == scale.first) { scale.first -= 1.; scale.last += 1.; }
        const auto span = scale.last - scale.first;
        const auto step = isStatic && span <= 90. ? 12. : tickExtent (span * 0.75) / 3.;
        scale.first = std::floor (scale.first / step) * step;
        scale.last = std::ceil (scale.last / step) * step;
    }
    const auto unit = series.metric == Metric::phaseRad ? 180. / juce::MathConstants<double>::pi : 1.;
    for (const auto& p : series.bins)
    {
        if (! inRange (p, scale.linear || stems) || (stems && p.x <= 0.)) continue;
        for (const auto& v : { p.pre, p.post })
            if (validValue (v)) scale.absolute = std::max (scale.absolute, std::abs (*v * unit));
        if (validValue (p.delta)) scale.change = std::max (scale.change, std::abs (*p.delta * unit));
        if (validValue (p.low) && validValue (p.high) && *p.low <= *p.high)
            scale.change = std::max ({ scale.change, std::abs (*p.low * unit), std::abs (*p.high * unit) });
    }
    double topDb = 0.;
    if (level)
    {
        for (const auto& p : series.bins)
            if (inRange (p, true))
                for (const auto& v : { p.pre, p.post })
                    if (validValue (v)) topDb = std::max (topDb, 6. * std::ceil (*v / 6.));
        scale.absolute = std::max (isStatic ? 72. : 36., 6. * std::ceil (scale.absolute / 6.));
        scale.absolute = std::ceil ((scale.absolute + topDb) / 36.) * 36. - topDb;
    }
    else scale.absolute = tickExtent (scale.absolute);
    scale.change = tickExtent (scale.change);
    if (sharedAbs > 0.) scale.absolute = sharedAbs;
    if (sharedDelta > 0.) scale.change = sharedDelta;
    const auto box = scale.axes;
    const bool deltaVisible = hasMeasuredDelta (series);
    const auto mark = [] (double step, int i) {
        return number (step * i, juce::jlimit (0, 7, 1 - int (std::floor (std::log10 (step)))));
    };
    for (int i = -3; i <= 3; ++i)
    {
        const auto y = scale.y (double (i), 3.);
        line (g, { float (box.getX()), y }, { float (box.getRight()), y }, i == 0 ? muted : grid);
        if (deltaVisible) label (g, c, mark (scale.change / 3., i), { area.getX(), int (y) - 9, 55, 18 },
               cyan, 12, juce::Justification::centredRight);
        const auto absoluteLabel = level ? number (topDb - (3. - i) * (scale.absolute + topDb) / 6., 0)
                                        : mark (scale.absolute / 3., i);
        label (g, c, absoluteLabel, { box.getRight() + 5, int (y) - 9, 55, 18 }, gold, 12);
    }
    const auto centre = [&] (std::size_t bin) {
        return float (box.getX()) + (float (bin) + 0.5f) * float (box.getWidth()) / float (series.bins.size());
    };
    if (stems)
    {
        int end = box.getX();
        for (std::size_t i = 0; i < series.bins.size(); ++i)
        {
            const auto& bin = series.bins[i];
            const int x = int (centre (i));
            if (x < end || ! inRange (bin, true) || bin.x <= 0.) continue;
            label (g, c, stemHz (bin.x), { x - 31, box.getBottom() + 3, 62, 19 },
                   muted, 12, juce::Justification::centred);
            end = x + 62;
        }
    }
    else if (scale.linear)
    {
        const auto xUnit = isStatic ? "" : " ms";
        const int ticks = isStatic && scale.last - scale.first <= 96. ? std::max (1, int (std::round ((scale.last - scale.first) / 12.))) : 4;
        for (int i = 0; i <= ticks; ++i)
        {
            const auto at = scale.first + (scale.last - scale.first) * i / ticks;
            const auto x = scale.x (at);
            line (g, { x, float (box.getY()) }, { x, float (box.getBottom()) }, grid);
            label (g, c, number (at, isStatic ? 0 : 2) + (i == ticks ? xUnit : ""), { int (x) - 43, box.getBottom() + 3, 86, 19 },
                   muted, 12, juce::Justification::centred);
        }
    }
    else for (const auto hz : { 20, 100, 1000, 10000, 20000 })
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
            if (! inRange (p, scale.linear || stems) || (stems && p.x <= 0.) || ! validValue (v)) { last.reset(); continue; }
            const auto y = ! level || fill ? scale.y (*v * unit, extent)
                         : float (box.getY()) + float ((topDb - *v) / (topDb + scale.absolute)) * float (box.getHeight());
            Dot here { stems ? centre (std::size_t (&p - series.bins.data())) : scale.x (p.x), y };
            if (stems)
            {
                const float side = ! fill && validValue (p.pre) && validValue (p.post) ? 4.f : 0.f;
                here.x = juce::jlimit (box.getX() + 2.f, box.getRight() - 2.f, here.x + (member == &SampleBin::pre ? -side : side));
                line (g, { here.x, fill ? baseline : float (box.getBottom()) }, here, ink, thickness);
                g.setColour (ink);
                g.fillEllipse (here.x - 1.6f, here.y - 1.6f, 3.2f, 3.2f);
                continue;
            }
            if (fill && validValue (p.low) && validValue (p.high) && *p.low <= *p.high)
                line (g, { here.x, scale.y (*p.low * unit, extent) }, { here.x, scale.y (*p.high * unit, extent) },
                      cyan.withAlpha (0.42f), 3.f);
            if (last && last->x < here.x)
            {
                line (g, *last, here, ink, thickness);
            }
            else { g.setColour (ink); g.fillEllipse (here.x - 1, here.y - 1, 2.f, 2.f); }
            last = here;
        }
    };
    if (! stems) deltaWash (g, series, scale.y (0., scale.change), [&] (const SampleBin& p) -> std::optional<Dot> {
        if (! inRange (p, scale.linear) || ! validValue (p.delta)) return std::nullopt;
        return Dot { scale.x (p.x), scale.y (*p.delta * unit, scale.change) };
    });
    draw (&SampleBin::delta, scale.change, cyan, 1.4f, true);
    draw (&SampleBin::pre, scale.absolute, pre, 1.25f, false);
    draw (&SampleBin::post, scale.absolute, gold, 2.f, false);
}
void chainStroke (juce::Graphics& g, const juce::Path& path, juce::Colour ink, bool second)
{
    g.setColour (ink.withMultipliedAlpha (second ? 0.66f : 1.f));
    g.strokePath (path, juce::PathStrokeType (second ? 1.f : 2.f));
}
void comparison (juce::Graphics& g, const presentation::Context& c, const SignalSnapshot& snap,
                 const MeasureLayout& layout)
{
    surface (g, layout.main);
    auto panel = layout.main;
    auto legend = panel.removeFromBottom (26).reduced (36, 0);
    FrequencyScale scale { panel.reduced (54, 25).withTrimmedRight (28) };
    const auto box = scale.axes;
    if (box.getWidth() < 150 || box.getHeight() < 84) return;
    constexpr double degrees = 180. / juce::MathConstants<double>::pi;
    for (const auto& chain : snap.results)
        for (const auto& p : chain.bins)
        {
            if (! inRange (p)) continue;
            for (const auto& v : { p.pre, p.post })
                if (validValue (v)) scale.absolute = std::max (scale.absolute, std::abs (*v) * degrees);
            for (const auto& v : { p.delta, p.low, p.high })
                if (validValue (v)) scale.change = std::max (scale.change, std::abs (*v) * degrees);
        }
    scale.absolute = tickExtent (scale.absolute);
    scale.change = tickExtent (scale.change);
    label (g, c, juce::String::fromUTF8 (u8"Δ  ·  °"), panel.withHeight (17).withTrimmedLeft (12), cyan, 13);
    label (g, c, juce::String::fromUTF8 (u8"PRE / POST  ·  °"), panel.withHeight (17).withTrimmedRight (12),
           gold, 13, juce::Justification::centredRight);
    const auto tick = [] (int i, double extent) {
        const auto v = extent * i / 3.;
        if (i == 0 || std::abs (v - std::round (v)) < 1.e-9) return number (v, 0);
        return number (v, juce::jlimit (1, 7, 1 - int (std::floor (std::log10 (extent / 3.)))));
    };
    for (int i = -3; i <= 3; ++i)
    {
        const auto y = scale.y (double (i), 3.);
        line (g, { float (box.getX()), y }, { float (box.getRight()), y }, i == 0 ? muted : grid);
        label (g, c, tick (i, scale.change), { panel.getX(), int (y) - 9, 49, 18 }, cyan, 12, juce::Justification::centredRight);
        label (g, c, tick (i, scale.absolute), { box.getRight() + 33, int (y) - 9, 49, 18 }, gold, 12);
    }
    for (const int hz : { 20, 100, 1000, 10000, 20000 })
    {
        const auto x = scale.x (hz);
        line (g, { x, float (box.getY()) }, { x, float (box.getBottom()) }, grid);
        const auto name = hz < 1000 ? juce::String (hz) : juce::String (hz / 1000) + (hz == 20000 ? "k Hz" : "k");
        label (g, c, name, { int (x) - 24, box.getBottom() + 3, 48, 19 }, muted, 12, juce::Justification::centred);
    }
    struct Tag { Dot endpoint; juce::Colour ink; juce::String name; };
    std::array<Tag, 6> tags {};
    int used = 0;
    const int stride = legend.getWidth() / 6;
    for (int i = 0; i < 2; ++i)
    {
        const auto& chain = snap.results[std::size_t (i)];
        const auto& focus = chain.bins[chain.focus];
        const juce::String tag (i ? "B" : "A");
        const auto series = [&] (auto member, int j, juce::Colour ink, juce::String name) {
            std::optional<Dot> last;
            juce::Path path;
            std::optional<Dot> endpoint;
            const auto extent = j == 2 ? scale.change : scale.absolute;
            std::vector<float> trend;
            trend.reserve (chain.bins.size());
            for (const auto& p : chain.bins)
            {
                const auto& v = p.*member;
                if (! inRange (p) || ! validValue (v))
                {
                    trend.push_back (std::numeric_limits<float>::quiet_NaN());
                    last.reset();
                    continue;
                }
                trend.push_back (float (*v));
                const Dot here { scale.x (p.x), scale.y (*v * degrees, extent) };
                if (last && here.x > last->x) path.lineTo (here);
                else path.startNewSubPath (here);
                last = here;
                endpoint = here;
            }
            if (i == 0 && j == 2)
                deltaWash (g, chain, float (box.getCentreY()), [&] (const SampleBin& p) -> std::optional<Dot> {
                    if (! inRange (p) || ! validValue (p.delta)) return std::nullopt;
                    return Dot { scale.x (p.x), scale.y (*p.delta * degrees, extent) };
                });
            chainStroke (g, path, ink, i != 0);
            if (endpoint) tags[std::size_t (used++)] = { *endpoint, ink.withMultipliedAlpha (i ? 0.76f : 1.f), tag };
            const int k = 3 * i + j;
            const auto key = legend.withTrimmedLeft (k * stride).withWidth (stride);
            juce::Path sample;
            sample.startNewSubPath (float (key.getX()), float (key.getCentreY()));
            sample.lineTo (float (key.getX() + 21), float (key.getCentreY()));
            chainStroke (g, sample, ink, i != 0);
            const auto title = tag + "  " + name;
            label (g, c, title, key.withTrimmedLeft (26), ink, 13);
            const auto& selected = focus.*member;
            const auto reading = inRange (focus) && validValue (selected)
                ? number (*selected * degrees, 2) + juce::String::fromUTF8 (u8" °")
                : juce::String::fromUTF8 (u8"—");
            card (g, c, layout.row (k, 6), title, reading, trend);
        };
        series (&SampleBin::delta, 2, cyan, juce::String::fromUTF8 (u8"Δ"));
        series (&SampleBin::pre, 0, pre, "PRE");
        series (&SampleBin::post, 1, gold, "POST");
        label (g, c, tag + "   " + (inRange (focus) ? number (focus.x) + " Hz" : focus.missingReason),
               layout.controls.withTrimmedLeft (i * 210).withWidth (200), muted, 14);
    }
    // Keep the six labels distinct even when the responses converge near zero.
    std::stable_sort (tags.begin(), tags.begin() + used, [] (const Tag& a, const Tag& b) {
        return a.endpoint.y < b.endpoint.y;
    });
    int floor = box.getY();
    for (int index = 0; index < used; ++index)
    {
        const auto& t = tags[std::size_t (index)];
        const auto right = box.getRight();
        const int y = juce::jlimit (floor, box.getBottom() - 14 * (used - index - 1),
                                    int (std::round (t.endpoint.y)) + 7 * (2 * index - used + 1));
        floor = y + 14;
        line (g, { float (right + 2), t.endpoint.y }, { float (right + 15), float (y) },
              t.ink.withMultipliedAlpha (0.65f), 1.f);
        label (g, c, t.name, { right + 17, y - 7, 14, 14 }, t.ink, 12);
    }
}
bool measuredLoad (juce::Graphics& g, const presentation::Context& c,
                   const SignalSnapshot& snap, const MeasureLayout& layout)
{
    auto head = layout.header;
    label (g, c, "PROCESSING LOAD   /   ms", head.removeFromLeft (278), gold, 16);
    const auto& plan = snap.selection;
    surface (g, layout.main);
    const auto box = layout.main.reduced (38, 24);
    const auto missing = juce::String::fromUTF8 (u8"—");
    const auto invalid = [&] { label (g, c, missing, box, muted, 17, juce::Justification::centred); return true; };
    if (snap.results.size() != 2 || ! plan.locked || plan.recipeCode != 44 || plan.family != "CPU" || plan.repeats != 3
        || plan.segments.size() != 1 || plan.segments.front().wave != Wave::pink) return invalid();
    const auto& a = snap.results[snap.results.front().reference == "P50" ? 0 : 1];
    const auto& b = snap.results[snap.results.front().reference == "P50" ? 1 : 0];
    if (a.reference != "P50" || b.reference != "P99" || ! a.matches (snap.selection) || ! b.matches (snap.selection)
        || ! a.supportsPlot() || ! b.supportsPlot() || a.metric != b.metric || a.trial != b.trial
        || a.revision != b.revision || a.focus != b.focus || a.bins.size() != b.bins.size() || a.bins[a.focus].x != snap.selection.buffer
        || box.getHeight() < 32 || a.bins.size() > static_cast<std::size_t> (box.getHeight() / 32)) return invalid();
    const auto valid = [] (const SampleBin& low, const SampleBin& high) {
        return inRange (low, true) && inRange (high, true) && validValue (low.post)
            && validValue (high.post) && *low.post > 0. && *low.post <= *high.post;
    };
    label (g, c, "CHAIN   /   PINK 3/3   /   PASSIVE", head, muted, 14);
    const auto budget = [&] (double n) { return 1000. * n / snap.selection.sampleRate; };
    double limit {}, previous {};
    for (std::size_t i = 0; i < a.bins.size(); ++i)
    {
        const auto& med = a.bins[i]; const auto& peak = b.bins[i];
        if (! std::isfinite (med.x) || med.x <= previous || med.x > 1.e8 || med.x != peak.x || std::floor (med.x) != med.x)
            return invalid();
        previous = med.x;
        limit = std::max (limit, budget (med.x));
        if (valid (med, peak)) limit = std::max (limit, *peak.post);
    }
    limit = tickExtent (limit);
    const auto x = [&] (double ms) { return float (box.getX()) + float (ms / limit * box.getWidth()); };
    for (int k = 0; k <= 6; ++k)
    {
        const double t = limit * k / 6.;
        line (g, { x (t), float (box.getY()) }, { x (t), float (box.getBottom()) }, grid);
        label (g, c, number (t, limit < 6. ? 2 : 1), { int (x (t)) - 26, box.getBottom(), 52, 19 }, muted, 12, juce::Justification::centred);
    }
    const int count = int (a.bins.size());
    const int height = box.getHeight() / count;
    for (int i = 0; i < count; ++i)
    {
        const auto& med = a.bins[std::size_t (i)]; const auto& peak = b.bins[std::size_t (i)];
        const auto block = number (med.x, 0);
        const auto ms = budget (med.x);
        const int y = box.getY() + i * height;
        label (g, c, "BUFFER " + block, { box.getX(), y, 131, 16 }, muted, 12);
        const float base = float (y + height - 5);
        line (g, { x (0.), base }, { x (limit), base }, grid, 1.f);
        line (g, { x (ms), base }, { x (ms), float (y + 17) }, muted, 1.f);
        const auto ok = valid (med, peak);
        if (ok)
        {
            line (g, { x (0.), base - 3 }, { x (*peak.post), base - 3 }, cyan, 3.f);
            line (g, { x (0.), base - 8 }, { x (*med.post), base - 8 }, gold, 3.f);
        }
        const auto pct = ok ? number (*peak.post * 100. / ms, 1) + "%" : missing;
        const auto both = ok ? number (*med.post, 2) + " / " + number (*peak.post, 2) : missing;
        const auto medianPct = ok ? number (*med.post * 100. / ms, 1) + "%" : missing;
        const auto stats = (count <= 3 ? juce::String() : both + " ms   ") + "P50  " + medianPct + "    P99  " + pct;
        label (g, c, stats, { box.getX() + 114, y, box.getWidth() - 114, 16 }, cyan, 12, juce::Justification::centredRight);
        if (count <= 3)
        {
            card (g, c, layout.row (2 * i, count * 2), block + "  P50 / P99", both);
            card (g, c, layout.row (2 * i + 1, count * 2), block + "  BUDGET", number (ms, 2) + " ms");
        }
        else if (std::size_t (i) == a.focus)
        {
            card (g, c, layout.row (0, 3), block + "  P50 / P99", both);
            card (g, c, layout.row (1, 3), "BUDGET", number (ms, 2) + " ms");
            card (g, c, layout.row (2, 3), "P99", pct);
        }
    }
    auto key = layout.controls;
    label (g, c, "P50   median", key.removeFromLeft (145), gold, 14);
    label (g, c, "P99   tail", key.removeFromLeft (130), cyan, 14);
    label (g, c, "BUDGET   /   ms", key, muted, 14);
    return true;
}
#include "SignalMapPainter.cpp"
}
bool paintSeries (juce::Graphics& g, const presentation::Context& c, const SignalSnapshot& snap,
                  const MeasureLayout& layout)
{
    using namespace plot;
    const auto& plan = snap.selection;
    const auto blank = [&] {
        if (! plan.passive()) return false;
        label (g, c, juce::String::fromUTF8 (u8"—"), layout.main, muted, 16, juce::Justification::centred);
        return true; // Never fall through to the plan or a previous observation.
    };
    if (snap.viewingPlan || snap.results.empty()) return blank();
    const auto& s = snap.results[snap.resultIndex()];
    if (! s.matches (plan) || ! s.supportsPlot()) return blank();
    if (plan.passive() && (! plan.locked || snap.phaseComparison
        || ! ((plan.recipeCode == 44 && plan.family == "CPU" && s.metric == Metric::load)
           || (plan.recipeCode == 10 && plan.family == "SYNC" && s.metric == Metric::loopback)
           || (plan.recipeCode == 30 && plan.family == "THD+N" && s.metric == Metric::harmonicDbc
               && s.band == "HARMONICS" && snap.results.size() == 1)))) return blank();
    auto head = layout.header;
    if (! snap.phaseComparison && s.metric == Metric::load) return measuredLoad (g, c, snap, layout);
    if (! snap.phaseComparison && s.metric == Metric::decay) return measuredDecay (g, c, snap, layout);
    if (! snap.phaseComparison && s.metric == Metric::loopback) return measuredLoopback (g, c, snap, layout);
    if (! snap.phaseComparison && s.metric == Metric::loudness) return measuredLoudness (g, c, snap, layout);
    if (! snap.phaseComparison && s.metric == Metric::stereo) return measuredMatrix (g, c, snap, layout);
    if (! snap.phaseComparison && (s.metric == Metric::aliasDbc || (s.metric == Metric::harmonicDbc && s.band == "SWEEP")))
        return measuredMap (g, c, snap, layout);
    if (snap.phaseComparison)
    {
        if (! snap.hasPhasePair()) { label (g, c, "A/B    —", head, muted, 16); return true; }
        label (g, c, juce::String::fromUTF8 (u8"PHASE  ·  A/B  ·  °"), head.removeFromLeft (180), gold, 16);
        label (g, c, juce::String::fromUTF8 (u8"Δ  POST − PRE"), head.removeFromRight (layout.rail.getWidth()), cyan, 14);
        label (g, c, s.reference + "  " + s.band, head, muted, 13, juce::Justification::centred);
        comparison (g, c, snap, layout);
        return true;
    }
    const bool phase = s.metric == Metric::phaseRad;
    const auto shown = phase ? juce::String::fromUTF8 (u8"°") : s.unit;
    const bool envelope = s.metric == Metric::envelopeDb;
    const bool isStatic = s.metric == Metric::staticDb, harmonic = s.metric == Metric::harmonicDbc;
    const bool stems = s.metric == Metric::imdDbc || (harmonic && s.band == "HARMONICS");
    const bool level = isStatic || envelope || stems, linear = level || s.metric == Metric::impulse;
    const auto deltaUnit = level ? juce::String ("dB") : shown;
    const auto xUnit = isStatic ? " dBFS" : linear && ! stems ? " ms" : " Hz";
    const auto heading = harmonic ? (stems ? "HARMONICS" : "THD") : stems ? "IMD" : envelope ? "ATTACK / RELEASE" : level ? "STATIC" : linear ? "IMPULSE" : phase ? "PHASE" : s.metric == Metric::responseDb ? "RESPONSE" : "GROUP DELAY";
    const double factor = phase ? 180. / juce::MathConstants<double>::pi : 1.;
    label (g, c, juce::String (heading) + juce::String::fromUTF8 (u8"  ·  ") + shown, head.removeFromLeft (envelope ? 236 : 178), gold, 16);
    if (hasMeasuredDelta (s)) label (g, c, juce::String::fromUTF8 (u8"Δ  ·  ") + deltaUnit, head.removeFromRight (layout.rail.getWidth()), cyan, 14);
    auto legend = s.reference + "  " + s.band;
    const double upperHz = std::min (20000., snap.selection.sampleRate * 0.5);
    if (harmonic && s.reference == "THD" && s.band == "LEVEL x FREQ")
        legend += juce::String::fromUTF8 (u8"    ≤ ") + number (upperHz, upperHz == std::floor (upperHz) ? 0 : 1) + " Hz";
    label (g, c, legend, head, muted, 13, juce::Justification::centred);
    frequencyCurve (g, c, s, layout.main);
    const auto& p = s.bins[s.focus];
    const auto read = [&] (const std::optional<double>& v, bool delta) {
        if (! inRange (p, linear) || (stems && p.x <= 0.) || ! validValue (v)) return juce::String::fromUTF8 (u8"—");
        return number (*v * factor, 3) + " " + (delta ? deltaUnit : shown);
    };
    auto foot = layout.controls;
    const auto present = [&] (int index, auto field, const juce::String& name, juce::Colour colour, float thickness) {
        std::vector<float> trend;
        trend.reserve (s.bins.size());
        for (const auto& row : s.bins)
            trend.push_back (inRange (row, linear) && (! stems || row.x > 0.) && validValue (row.*field)
                           ? float (*(row.*field)) : std::numeric_limits<float>::quiet_NaN());
        card (g, c, layout.row (index, 3),
              index == 2 ? juce::String::fromUTF8 (u8"Δ POST − PRE") : name, read (p.*field, index == 2), trend);
        if (std::none_of (trend.begin(), trend.end(), [] (float v) { return std::isfinite (v); })) return;
        const auto key = foot.removeFromLeft (80);
        const auto y = float (key.getCentreY());
        line (g, { float (key.getX()), y }, { float (key.getX() + 21), y }, colour, thickness);
        label (g, c, name, key.withTrimmedLeft (26), colour, 14);
    };
    present (0, &SampleBin::pre, "PRE", pre, 1.25f);
    present (1, &SampleBin::post, "POST", gold, 2.f);
    present (2, &SampleBin::delta, juce::String::fromUTF8 (u8"Δ"), cyan, 1.4f);
    label (g, c, inRange (p, linear) ? number (p.x, 2) + xUnit : p.missingReason, foot, muted, 14);
    return true;
}
}
