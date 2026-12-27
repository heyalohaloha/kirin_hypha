#pragma once
// Included inside plot (SignalPlanPainter.cpp): what every finished SIGNAL figure shares.
// One sentence on top, three short cards beside, a large figure in between.
inline void signalCard (juce::Graphics& g, const presentation::Context& c, const MeasureLayout& layout, int i,
                        const juce::String& title, const juce::String& value, const juce::String& note)
{
    const auto area = layout.row (i, 3).withTrimmedLeft (layout.planInset());
    surface (g, area);
    g.setColour (grid);
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 4.f, 1.f);
    const auto lines = juce::StringArray::fromLines (note);
    auto text = area.withSizeKeepingCentre (area.getWidth() - 14, juce::jmin (juce::jmax (78, 45 + 16 * lines.size()), area.getHeight()));
    const auto face = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
    const auto fit = [&] (const juce::String& words, float size, float floor, float by = 0.5f) {
        while (size > floor && text_style::shownWidth (labelFont (face, size), displaySigns (words)) > float (text.getWidth())) size -= by;
        return size;
    };
    label (g, c, title, text.removeFromTop (18), muted, fit (title, 13.f, 12.f));
    label (g, c, value, text.removeFromTop (27), gold, fit (value, 21.f, 12.f, 1.f));
    g.setColour (muted);
    g.setFont (labelFont (labelFont (c, typography::TextRole::status), 13.0f));
    if (lines.size() < 3) { text_style::drawLines (g, displaySigns (note), text, juce::Justification::topLeft, 2); return; }
    for (const auto& words : lines)
        text_style::drawLines (g, displaySigns (words), text.removeFromTop (16), juce::Justification::topLeft, 1); // one size for every line
}
struct SignalFigureRoom
{
    MeasureLayout layout; // main is the figure's panel
    bool compact {};
};
// The sentence sits where the sine answer's does. When it cannot stand on one line it
// takes two at the top of the figure: it is never cut.
inline SignalFigureRoom signalHeading (juce::Graphics& g, const presentation::Context& c, const MeasureLayout& standard,
                                       const juce::String& answer, bool reason, bool left)
{
    const auto sentence = sidedWords (answer, left && ! reason);
    SignalFigureRoom room { standard, standard.main.getWidth() < 420 };
    if (room.compact) room.layout.main = standard.main.withRight (standard.rail.getRight());
    auto head = standard.header.withRight (standard.rail.getRight());
    const auto ink = reason ? muted : gold;
    const auto face = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
    const bool ja = i18n::current() == i18n::Language::japanese;
    if (! room.compact)
        label (g, c, juce::String::fromUTF8 (ja ? u8"測定結果" : "Result"), head.removeFromLeft (92), gold, 18);
    auto size = 18.f;
    const auto wide = [&] { return text_style::shownWidth (labelFont (face, size), displaySigns (sentence)); };
    while (size > 14.f && wide() > float (head.getWidth())) size -= 0.5f;
    if (! room.compact && wide() <= float (head.getWidth()))
    {
        label (g, c, sentence, head, ink, size, juce::Justification::centred);
        surface (g, room.layout.main);
        return room;
    }
    surface (g, room.layout.main);
    auto inner = room.layout.main.reduced (room.compact ? 4 : 12, 2);
    auto words = inner.removeFromTop (room.compact ? 30 : 38);
    g.setColour (ink);
    g.setFont (labelFont (face, room.compact ? 12.f : 15.f));
    text_style::drawLines (g, displaySigns (sentence), words, juce::Justification::centred, 2);
    room.layout.main = room.layout.main.withTrimmedTop (words.getHeight());
    return room;
}
// The line under the figure: the reading on the left, a short note on the right.
// Where both do not fit, the note stays.
inline float signalLineWidth (const presentation::Context& c, const juce::String& words)
{
    const auto face = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
    return text_style::shownWidth (labelFont (face, 13.f + float (faceUp (c))), displaySigns (words));
}
inline bool signalNote (juce::Graphics& g, const presentation::Context& c, Box room, const juce::String& note, const juce::String& reading)
{
    const auto width = int (std::ceil (signalLineWidth (c, note))) + 8;
    faceLabel (g, c, note, room.removeFromRight (juce::jmin (width, room.getWidth())), muted, 13, juce::Justification::centredRight);
    return signalLineWidth (c, reading) + 12.f <= float (room.getWidth());
}
// The plot inside a panel, leaving room for the numbers of both axes.
inline juce::Rectangle<float> signalPlot (const SignalFigureRoom& room)
{
    auto box = room.layout.main.reduced (room.compact ? 4 : 12, room.compact ? 3 : 10);
    box.removeFromLeft (room.compact ? 28 : 42);
    box.removeFromRight (room.compact ? 8 : 22);
    box.removeFromBottom (room.compact ? 14 : 24);
    box.removeFromTop (room.compact ? 2 : 8);
    return box.toFloat();
}
// A round step that keeps at least `apart` pixels between two numbers of an axis.
inline double signalStep (double span, float pixels, float apart)
{
    const auto least = span * apart / juce::jmax (1.f, pixels);
    const auto decade = std::pow (10., std::floor (std::log10 (juce::jmax (1.e-9, least))));
    for (const auto n : { 1., 2., 5. }) if (n * decade >= least) return n * decade;
    return 10. * decade;
}
inline juce::String signalTick (double value, double step)
{ return number (std::abs (value) < step * 0.001 ? 0. : value, juce::jlimit (0, 4, int (std::ceil (-std::log10 (step) - 0.001)))); }
inline void signalRuler (juce::Graphics& g, const presentation::Context& c, juce::Rectangle<float> plot, bool compact,
                         double low, double high, bool across, const juce::String& unit)
{
    if (! (high > low)) return;
    const auto step = signalStep (high - low, across ? plot.getWidth() : plot.getHeight(), across ? (compact ? 56.f : 90.f) : (compact ? 18.f : 34.f));
    const auto size = compact ? 12.f : 13.f;
    for (auto v = std::ceil (low / step - 0.001) * step; v <= high + step * 0.001; v += step)
    {
        const auto u = float ((v - low) / (high - low));
        if (across)
        {
            const auto x = plot.getX() + u * plot.getWidth();
            line (g, { x, plot.getY() }, { x, plot.getBottom() }, grid.withAlpha (0.42f), 0.7f);
            const bool last = v + step > high + step * 0.001;
            faceLabel (g, c, signalTick (v, step) + (last ? " " + unit : juce::String {}),
                       { juce::roundToInt (x) - 34, juce::roundToInt (plot.getBottom()) + (compact ? 1 : 6), 68, compact ? 13 : 18 },
                       muted, size, juce::Justification::centred);
        }
        else
        {
            const auto y = plot.getBottom() - u * plot.getHeight();
            line (g, { plot.getX(), y }, { plot.getRight(), y }, grid.withAlpha (0.42f), 0.7f);
            faceLabel (g, c, signalTick (v, step), { juce::roundToInt (plot.getX()) - 48, juce::roundToInt (y) - 9, 42, 18 },
                       muted, size, juce::Justification::centredRight);
        }
    }
}
// The smooth curve, cut where the level jumps between two neighbours: one spline
// through an upright edge makes the points after it wave. The edge stays straight.
inline juce::Path signalPath (const std::vector<Dot>& at)
{
    juce::Path path;
    std::vector<Dot> piece;
    const auto close = [&] {
        if (piece.empty()) return;
        if (path.isEmpty()) path.startNewSubPath (piece.front()); else path.lineTo (piece.front());
        if (piece.size() > 1)
        {
            const auto curve = response_hero::smooth (piece);
            for (juce::Path::Iterator i (curve); i.next();)
                if (i.elementType == juce::Path::Iterator::cubicTo) path.cubicTo (i.x1, i.y1, i.x2, i.y2, i.x3, i.y3);
        }
        piece.clear();
    };
    for (const auto& p : at)
    {
        if (! piece.empty() && p.x - piece.back().x < 2.f && std::abs (p.y - piece.back().y) > 6.f) close();
        piece.push_back (p);
    }
    close();
    return path;
}
// The same light as the response figure. One point alone is a dot, never a line.
inline void signalCurve (juce::Graphics& g, const std::vector<Dot>& at, juce::Colour ink, bool compact)
{
    if (at.empty()) return;
    g.setColour (ink);
    if (at.size() == 1) { g.fillEllipse (juce::Rectangle<float> (4.f, 4.f).withCentre (at.front())); return; }
    const auto curve = signalPath (at);
    const auto stroke = [&] (float width, float alpha) {
        g.setColour (ink.withAlpha (alpha));
        g.strokePath (curve, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    stroke (compact ? 6.f : 12.f, 0.07f);
    stroke (compact ? 3.f : 5.5f, 0.18f);
    stroke (compact ? 1.7f : 2.2f, 1.f);
}
// One value, large, beside the point it belongs to and always inside the plot.
inline void signalMark (juce::Graphics& g, const presentation::Context& c, juce::Rectangle<float> plot, Dot at,
                        const juce::String& big)
{
    const auto face = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
    const int width = int (std::ceil (text_style::shownWidth (labelFont (face, 22.f + float (faceUp (c))), displaySigns (big)))) + 8;
    auto x = juce::roundToInt (at.x) + 14;
    if (float (x + width) > plot.getRight()) x = juce::roundToInt (at.x) - 14 - width;
    const auto y = juce::jlimit (int (plot.getY()), juce::jmax (int (plot.getY()), int (plot.getBottom()) - 28), juce::roundToInt (at.y) - 14);
    faceLabel (g, c, big, { x, y, width, 28 }, gold, 22);
}
inline void signalRing (juce::Graphics& g, Dot p)
{
    g.setColour (gold.withAlpha (0.16f));
    g.fillEllipse (juce::Rectangle<float> (26.f, 26.f).withCentre (p));
    g.setColour (gold);
    g.drawEllipse (juce::Rectangle<float> (15.f, 15.f).withCentre (p), 1.6f);
    g.fillEllipse (juce::Rectangle<float> (7.f, 7.f).withCentre (p));
}
// The unit of the upright axis, small, above its numbers.
inline void signalUnit (juce::Graphics& g, const presentation::Context& c, juce::Rectangle<float>& plot, const juce::String& unit)
{
    plot.removeFromTop (14.f);
    faceLabel (g, c, unit, { int (plot.getX()) - 48, int (plot.getY()) - 25, 42, 16 }, muted, 12, juce::Justification::centredRight);
}
// The names of the two sides, inside the top of the plot.
inline void signalSides (juce::Graphics& g, const presentation::Context& c, juce::Rectangle<float> plot)
{
    const bool ja = i18n::current() == i18n::Language::japanese;
    auto row = Box { int (plot.getX()) + 8, int (plot.getY()) + 2, 220, 18 };
    faceLabel (g, c, juce::String::fromUTF8 (ja ? u8"送った音" : "Sent"), row.removeFromLeft (84), cyan, 13);
    faceLabel (g, c, juce::String::fromUTF8 (ja ? u8"戻った音" : "Returned"), row.removeFromLeft (100), gold, 13);
}
