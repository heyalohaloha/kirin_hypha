#pragma once

// Included only by SignalResultPainter.cpp.
void chainStroke (juce::Graphics& g, const juce::Path& path, juce::Colour ink, bool second)
{
    g.setColour (ink.withMultipliedAlpha (second ? 0.66f : 1.f));
    g.strokePath (path, juce::PathStrokeType (second ? 1.f : 2.f,
        juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
        faceLabel (g, c, (i > 0 ? "+" : "") + tick (i, scale.change), { panel.getX(), int (y) - 10, 49, 20 }, cyan, 13, juce::Justification::centredRight);
        faceLabel (g, c, tick (i, scale.absolute), { box.getRight() + 33, int (y) - 10, 49, 20 }, gold, 13);
    }
    for (const int hz : { 20, 100, 1000, 10000, 20000 })
    {
        const auto x = scale.x (hz);
        line (g, { x, float (box.getY()) }, { x, float (box.getBottom()) }, grid);
        const auto name = hz < 1000 ? juce::String (hz) : juce::String (hz / 1000) + (hz == 20000 ? "k Hz" : "k");
        faceLabel (g, c, name, { int (x) - 24, box.getBottom() + 3, 48, 20 }, muted, 13, juce::Justification::centred);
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
            curve_runs::Trace path;
            juce::Path isolated;
            std::optional<Dot> endpoint;
            bool connected = false;
            const auto finishRun = [&] {
                if (last && ! connected) {
                    const float radius = i ? 0.5f : 1.f;
                    isolated.addEllipse (last->x - radius, last->y - radius, radius * 2.f, radius * 2.f);
                }
                path.gap();
                last.reset();
                connected = false;
            };
            const auto extent = j == 2 ? scale.change : scale.absolute;
            std::vector<float> trend;
            trend.reserve (chain.bins.size());
            for (const auto& p : chain.bins)
            {
                const auto& v = p.*member;
                if (! inRange (p) || ! validValue (v))
                {
                    trend.push_back (std::numeric_limits<float>::quiet_NaN());
                    finishRun();
                    continue;
                }
                trend.push_back (float (*v));
                const Dot here { scale.x (p.x), scale.y (*v * degrees, extent) };
                if (last && here.x > last->x) connected = true;
                else finishRun();
                path.add (here);
                last = here;
                endpoint = here;
            }
            if (i == 0 && j == 2)
                deltaWash (g, chain, float (box.getCentreY()), [&] (const SampleBin& p) -> std::optional<Dot> {
                    if (! inRange (p) || ! validValue (p.delta)) return std::nullopt;
                    return Dot { scale.x (p.x), scale.y (*p.delta * degrees, extent) };
                });
            finishRun();
            chainStroke (g, path.path(), ink, i != 0);
            g.fillPath (isolated);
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
                ? (j == 2 ? display_number::signedFixed (*selected * degrees, 2) : number (*selected * degrees, 2))
                      + juce::String::fromUTF8 (u8" °")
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
        faceLabel (g, c, t.name, { right + 16, y - 9, 18, 18 }, t.ink, 13);
    }
}
