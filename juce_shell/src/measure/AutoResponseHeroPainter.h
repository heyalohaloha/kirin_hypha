#pragma once
// Included inside plot, after AutoFaceText.h and MeasureFrequencyText.h.
inline juce::String signedDb (double value)
{
    const auto text = number (value, 2);
    return (value > 0. && text.getDoubleValue() != 0. ? "+" : "") + text + " dB";
}
// One sentence of what was measured. It says "the same at every level" only when
// every tone settled and agreed; with anything missing it says less, not more.
inline juce::String measuredSentence (const response_hero::Figure& f)
{
    const bool ja = i18n::current() == i18n::Language::japanese;
    const auto text = [ja] (const char* japanese, const char* english) {
        return ja ? juce::String::fromUTF8 (japanese) : juce::String (english);
    };
    const auto* peak = f.largest();
    if (peak == nullptr) return {};
    const auto effect = response_hero::largestLevelEffect (f);
    if (std::abs (effect.change) >= 0.05)
    {
        const auto direction = response_hero::levelDirection (f);
        const auto prefix = direction < 0
            ? text (u8"大きい音ほど下がります。音量による差は最大 ", "Louder sounds come down more, by up to ")
            : direction > 0
                ? text (u8"大きい音ほど上がります。音量による差は最大 ", "Louder sounds come up more, by up to ")
                : text (u8"測定できた点で、音量による差は最大 ", "Among the measured points, the level-dependent change is up to ");
        return prefix + number (std::abs (effect.change), 1) + text (u8" dB。", " dB.");
    }
    const bool same = response_hero::sameAtEveryLevel (f);
    if (std::abs (peak->db) < 0.05)
        return same && response_hero::zeroAtEveryTone (f) && f.measured == f.planned
            ? text (u8"音量の変化はありません。測定した周波数と音量のすべてで 0.0 dB。", "Level unchanged: 0.0 dB at every frequency and level measured.")
            : juce::String {};
    // "Measured" is part of the claim: a change narrower than the gap between two
    // sweep readings can be larger than any of them. One gain at every frequency
    // has no place to name.
    double low = peak->db, high = peak->db;
    for (const auto& run : f.runs) for (const auto& r : run) { low = std::min (low, r.db); high = std::max (high, r.db); }
    const bool level = f.measured == f.planned && high - low < 0.05;
    const auto where = measuredPlaceText (peak->hz);
    // どれだけ大きく・小さくなったかを言葉で言う。符号だけでは読み違える。
    const bool up = peak->db > 0.;
    const auto amount = number (std::abs (peak->db), 2) + " dB";
    const auto change = ja ? amount + (up ? text (u8" 大きくなりました。", "") : text (u8" 小さくなりました。", ""))
                           : amount + (up ? " louder" : " quieter");
    return (level ? (ja ? text (u8"測定したどの周波数も ", "") + change : change + " at every frequency measured.")
                  : (ja ? text (u8"測定内の最大は ", "") + where + text (u8"。", "") + change
                        : "Largest measured change: " + change + " at " + where + "."))
        + (same ? text (u8"測定したどの音量でも同じです。", " The same at every level measured.") : juce::String {});
}
// Whose sound the sentence is about, said only when the right side is not known to read the same.
inline juce::String responseSentence (const response_hero::Figure& f)
{
    return sidedWords (measuredSentence (f), f.leftOnly);
}
inline juce::Colour toneInk (double level) noexcept
{
    return cyan.interpolatedWith (gold, float (juce::jlimit (0., 1., (level + 24.) / 24.)));
}
inline void paintResponseHero (juce::Graphics& g, const presentation::Context& c, const MeasureLayout& layout,
                               const response_hero::Figure& f, PointId selected, bool finished)
{
    const auto plane = response_hero::plane (layout, f);
    const auto plot = plane.plot;
    if (plot.getWidth() < 60.f || plot.getHeight() < 30.f) return;
    const bool compact = layout.compactInventory || layout.main.getWidth() < 420;
    // The room itself: a quiet light rises from 0 dB, brighter where sound was added.
    const auto zero = plane.at (20., 0.).y;
    for (const int hz : { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 })
    {
        const bool named = hz == 20 || hz == 100 || hz == 1000 || hz == 10000 || hz == 20000;
        const auto x = plane.at (hz, 0.).x;
        line (g, { x, plot.getY() }, { x, plot.getBottom() }, grid.withAlpha (named ? 0.55f : 0.24f), 0.7f);
        if (named)
            faceLabel (g, c, hz < 1000 ? juce::String (hz) : juce::String (hz / 1000) + "k",
                       { juce::roundToInt (x) - 18, juce::roundToInt (plot.getBottom()) + (compact ? 2 : 9), 36, compact ? 13 : 18 }, muted, compact ? 12.f : 13.f,
                       juce::Justification::centred);
    }
    const auto span = plane.top - plane.bottom;
    double step = 60.;
    for (const auto s : { 1., 2., 3., 6., 12., 24., 48. })
        if (s / span * plot.getHeight() >= (compact ? 18.f : 34.f)) { step = s; break; }
    for (auto db = std::ceil (plane.bottom / step) * step; db <= plane.top + 0.001; db += step)
    {
        const auto y = plane.at (20., db).y;
        const bool centre = std::abs (db) < 0.001;
        line (g, { plot.getX(), y }, { plot.getRight(), y }, centre ? gold.withAlpha (0.42f) : grid.withAlpha (0.42f), centre ? 1.1f : 0.7f);
        faceLabel (g, c, (db > 0.001 ? "+" : "") + number (centre ? 0. : db, 0),
                   { juce::roundToInt (plot.getX()) - 42, juce::roundToInt (y) - 9, 36, 18 }, centre ? gold : muted, compact ? 12.f : 13.f,
                   juce::Justification::centredRight);
    }
    const juce::Graphics::ScopedSaveState saved (g);
    const auto stroke = [&g] (const juce::Path& path, juce::Colour ink, float width) {
        g.setColour (ink);
        g.strokePath (path, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    for (const auto& run : f.runs)
    {
        std::vector<Dot> at;
        for (const auto& r : run) at.push_back (plane.at (r.hz, r.db));
        if (at.size() < 2)
        {
            g.setColour (cyan);
            g.fillEllipse (juce::Rectangle<float> (4.f, 4.f).withCentre (at.front()));
            continue;
        }
        const auto curve = response_hero::smooth (at);
        auto body = curve;
        body.lineTo (at.back().x, zero);
        body.lineTo (at.front().x, zero);
        body.closeSubPath();
        juce::ColourGradient light (cyan.withAlpha (0.34f), 0.f, plot.getY(), cyan.withAlpha (0.34f), 0.f, plot.getBottom(), false);
        light.addColour (juce::jlimit (0.01, 0.99, double ((zero - plot.getY()) / plot.getHeight())), cyan.withAlpha (0.03f));
        g.setGradientFill (light);
        g.fillPath (body);
        stroke (curve, cyan.withAlpha (0.07f), 12.f);
        stroke (curve, cyan.withAlpha (0.18f), 5.5f);
        stroke (curve, cyan, compact ? 1.7f : 2.2f);
    }
    // Each tone keeps its own level: apart when the level changes the gain, on one
    // spot when it does not. A stem joins the levels of one frequency.
    const auto effect = response_hero::levelEffectToShow (f);
    const bool byLevel = effect.quiet != nullptr && std::abs (effect.change) >= 0.05;
    auto occupied = compact ? std::vector<juce::Rectangle<float>> {} : response_hero::annotationObstacles (plane, f, selected);
    const auto words = [&] (const juce::String& big, const juce::String& minor, Dot at, bool above, bool centred) {
        const auto font = [&] (float size) {
            return labelFont (labelFont (c, typography::TextRole::readout, typography::Composition::visualization), size + float (faceUp (c)));
        };
        const auto first = int (std::ceil (text_style::shownWidth (font (22.f), big))) + 4;
        const auto second = minor.isEmpty() ? 0 : int (std::ceil (text_style::shownWidth (font (14.f), minor))) + 10;
        const auto full = first + second + (second > 0 ? 4 : 0);
        const Dot preferred { centred ? at.x - float (full) / 2.f : at.x + 14.f,
                              centred ? (above ? at.y - 43.f : at.y + 14.f) : at.y - 14.f };
        if (const auto room = response_hero::safeAnnotation (plot, preferred, full, 28, occupied))
        {
            const auto x = room->getX(), y = room->getY();
            faceLabel (g, c, big, { x, y, first, 28 }, gold, 22);
            if (second > 0) faceLabel (g, c, minor, { x + first + 4, y + 5, second, 20 }, muted, 14);
            occupied.push_back (room->toFloat());
        }
    };
    std::vector<double> frequencies;
    for (const auto& t : f.tones)
        if (std::find (frequencies.begin(), frequencies.end(), t.hz) == frequencies.end()) frequencies.push_back (t.hz);
    for (const auto hz : frequencies)
    {
        std::vector<const response_hero::Tone*> stack;
        for (const auto& t : f.tones) if (t.hz == hz) stack.push_back (&t);
        std::sort (stack.begin(), stack.end(), [] (auto* a, auto* b) { return a->level < b->level; });
        const auto from = plane.at (hz, stack.front()->db), to = plane.at (hz, stack.back()->db);
        if (std::abs (to.y - from.y) > 5.f)
        {
            // A beam from the quietest tone to the loudest: how far level moves the gain.
            const auto half = compact ? 5.f : 13.f;
            g.setGradientFill ({ gold.withAlpha (0.02f), from, gold.withAlpha (0.34f), to, false });
            g.fillRoundedRectangle (juce::Rectangle<float> ({ to.x - half, from.y }, { to.x + half, to.y }), half * 0.35f);
            line (g, from, to, gold.withAlpha (0.38f), 1.2f);
        }
        const bool named = ! compact && byLevel && hz == effect.loud->hz;
        for (const auto* t : stack)
        {
            const auto p = plane.at (hz, t->db);
            const auto r = (compact ? 2.6f : 3.8f) + (t->origin == selected ? 1.4f : 0.f);
            g.setColour (paper);
            g.fillEllipse (juce::Rectangle<float> (2.f * r + 3.f, 2.f * r + 3.f).withCentre (p));
            g.setColour (toneInk (t->level));
            // A tone still moving is a ring over the range it was heard in, not a point.
            if (t->settled) g.fillEllipse (juce::Rectangle<float> (2.f * r, 2.f * r).withCentre (p));
            else
            {
                line (g, plane.at (hz, t->high), plane.at (hz, t->low), toneInk (t->level).withAlpha (0.6f), 1.4f);
                g.drawEllipse (juce::Rectangle<float> (2.f * r, 2.f * r).withCentre (p), 1.4f);
            }
            if (t->origin == selected) g.drawEllipse (juce::Rectangle<float> (2.f * r + 6.f, 2.f * r + 6.f).withCentre (p), 1.2f);
            if (! named) continue;
            const auto level = number (t->level, 0) + " dBFS";
            if (t == effect.loud) words (signedDb (t->db), level, p.translated (6.f, 0.f), false, false);
            // Beside its point, and clear of the response that runs through it.
            else if (std::abs (p.y - to.y) >= 24.f)
            {
                const Dot preferred { p.x + 20.f, p.y + (t == stack.front() ? -24.f : -9.f) };
                if (const auto room = response_hero::safeAnnotation (plot, preferred, 82, 18, occupied))
                {
                    faceLabel (g, c, level, *room, toneInk (t->level), 13);
                    occupied.push_back (room->toFloat());
                }
            }
        }
    }
    // The largest change, when one frequency owns it. A level-dependent gain is
    // told by the stems instead, and a flat line has no summit to name.
    const auto* peak = f.largest();
    const bool alone = peak != nullptr && std::abs (peak->db) >= 0.05 && ! byLevel
        && std::none_of (f.runs.begin(), f.runs.end(), [&] (const auto& run) {
               return std::any_of (run.begin(), run.end(), [&] (const auto& r) {
                   return std::abs (std::log2 (r.hz / peak->hz)) > 1. && std::abs (r.db) > std::abs (peak->db) - 0.1; }); });
    if (alone && ! compact)
    {
        const auto p = plane.at (peak->hz, peak->db);
        g.setColour (gold.withAlpha (0.16f));
        g.fillEllipse (juce::Rectangle<float> (26.f, 26.f).withCentre (p));
        g.setColour (gold);
        g.drawEllipse (juce::Rectangle<float> (15.f, 15.f).withCentre (p), 1.6f);
        occupied.push_back (juce::Rectangle<float> (26.f, 26.f).withCentre (p));
        words (signedDb (peak->db), measuredPlaceText (peak->hz), p, peak->db > 0., true);
    }
    if (finished)
    {
        // The longest answer also names its side: it takes smaller letters, never an ellipsis.
        const auto said = responseSentence (f);
        const auto room = layout.main.reduced (compact ? 6 : 12, compact ? 3 : 7).withHeight (compact ? 16 : 26);
        const auto base = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
        auto size = compact ? 12.f : 16.f;
        while (size > (compact ? 11.f : 13.f)
               && text_style::shownWidth (labelFont (base, size + float (faceUp (c))), said) > float (room.getWidth())) size -= 0.5f;
        faceLabel (g, c, said, room, gold, size);
    }
}
