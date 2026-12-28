#pragma once
#include "../signal/ProductDelayText.h"
#include "AutoResponseHero.h"
#include "AutoRunComparison.h"
#include "MeasureFrequencyText.h"
#include "../HyphaDialog.h"

// Two complete AUTO lists on one figure: the response of A, the response of B,
// and the light between them. Only what both lists measured is compared. When the
// responses match and the input level alone makes a difference, the level response is drawn.
namespace hypha::measure_face::auto_comparison
{
struct Curve
{
    response_hero::Figure figure;
    SignalSelection basis;
    bool wholeDelay {}; // its delay is read to about a sample, and is written "about n samples"
    bool empty() const noexcept { return figure.runs.empty(); }
};
inline Curve curveOf (const AutoSnapshot& list)
{
    Curve out;
    for (const auto& p : list.points)
        if (response_hero::addSweep (out.figure, list, p)) { out.basis = p.selection; break; }
    out.wholeDelay = std::any_of (list.points.begin(), list.points.end(), [] (const auto& p) {
        return p.selection.recipeCode == 10 && p.levels && (*p.levels)[0][1] == 1.; });
    return out;
}
inline bool sameSweep (const SignalSelection& a, const SignalSelection& b)
{
    if (a.sampleRate != b.sampleRate || a.buffer != b.buffer || a.repeats != b.repeats
        || a.segments.size() != b.segments.size()) return false;
    for (std::size_t i = 0; i < a.segments.size(); ++i)
    {
        const auto &x = a.segments[i], &y = b.segments[i];
        if (x.wave != y.wave || x.hz != y.hz || x.endHz != y.endHz || x.peakDbfs != y.peakDbfs
            || x.frames != y.frames || x.channel != y.channel) return false;
    }
    return true;
}
struct LevelChange { double input {}, a {}, b {}, delta {}; };
struct CurvePair
{
    Curve a, b;
    std::vector<response_hero::Reading> difference; // B minus A where both have a reading
    std::vector<LevelChange> levels;                // one tone at every input level both measured
    double toneHz {};                               // the tone of levels: the one that differs most
    bool everyFrequency {};
    bool unspoken {};                               // rows differ, but not at the levels drawn below
    bool missedLevels {};                           // an input level only one of them has a value at
    double laterSamples {};                         // B's delay minus A's, where both have one
    double lowest {}, highest {}, top { 3. }, bottom { -3. };
    const response_hero::Reading* largest() const noexcept
    {
        const response_hero::Reading* found = nullptr;
        for (const auto& r : difference) if (! found || std::abs (r.db) > std::abs (found->db)) found = &r;
        return found;
    }
    const LevelChange* largestLevel() const noexcept
    {
        const LevelChange* found = nullptr;
        for (const auto& l : levels) if (! found || std::abs (l.delta) > std::abs (found->delta)) found = &l;
        return found;
    }
    bool flat() const noexcept { return highest - lowest < 0.05; }
    bool byLevel() const noexcept
    {
        const auto* hz = largest();
        const auto* level = largestLevel();
        return hz && level && levels.size() >= 2 && std::abs (hz->db) < 0.05 && std::abs (level->delta) >= 0.05;
    }
    bool levelOwnsMost() const noexcept
    {
        const auto* hz = largest();
        const auto* level = largestLevel();
        return hz && level && ! byLevel() && std::abs (level->delta) >= std::abs (hz->db) + 0.1;
    }
    // "The largest difference" is about frequency alone as soon as a level below it reads more, in the digits shown.
    bool levelReadsMore() const noexcept
    {
        const auto* hz = largest();
        const auto* level = largestLevel();
        return hz && level && display_decimal::rounded (std::abs (level->delta), 2) > display_decimal::rounded (std::abs (hz->db), 2);
    }
    const LevelChange* spokenLevel() const noexcept { return byLevel() ? largestLevel() : otherLevel(); }
    // At most eight columns; the level the sentence names is always one of them.
    std::vector<const LevelChange*> rowLevels() const
    {
        std::vector<const LevelChange*> out;
        const int last = int (levels.size()) - 1, count = std::min (8, last + 1);
        for (int i = 0; i < count; ++i) out.push_back (&levels[std::size_t (count > last ? i : juce::roundToInt (double (i) * last / (count - 1)))]);
        const auto* spoken = spokenLevel();
        if (spoken == nullptr || std::find (out.begin(), out.end(), spoken) != out.end()) return out;
        auto nearest = out.begin() + 1;
        for (auto i = out.begin() + 1; i != out.end() - 1; ++i)
            if (std::abs ((*i)->input - spoken->input) < std::abs ((*nearest)->input - spoken->input)) nearest = i;
        *nearest = spoken;
        return out;
    }
    // The input level the sweep does not speak for: a larger difference than at any frequency, or another amount
    // than beside the sweep's own level. Without it the sentence would leave out what the level row shows.
    const LevelChange* otherLevel() const noexcept
    {
        if (byLevel() || levels.empty() || a.basis.segments.empty()) return nullptr;
        if (levelOwnsMost()) return largestLevel();
        const auto sweep = a.basis.segments.front().peakDbfs;
        const LevelChange *beside = &levels.front(), *found = nullptr;
        for (const auto& l : levels) if (std::abs (l.input - sweep) < std::abs (beside->input - sweep)) beside = &l;
        for (const auto& l : levels)
            if (const auto away = std::abs (l.delta - beside->delta); away >= 0.1 && (! found || away > std::abs (found->delta - beside->delta))) found = &l;
        return found;
    }
    // What the figure draws, by frequency or by input level.
    std::vector<std::vector<response_hero::Reading>> line (bool second) const
    {
        if (! byLevel()) return second ? b.figure.runs : a.figure.runs;
        std::vector<response_hero::Reading> out;
        for (const auto& l : levels) out.push_back ({ l.input, second ? l.b : l.a });
        return { out };
    }
};
inline std::optional<CurvePair> pairCurves (Curve a, Curve b, const Result& compared)
{
    if (compared.state != Result::State::ready || a.empty() || b.empty() || ! sameSweep (a.basis, b.basis)) return {};
    CurvePair out;
    std::map<double, double> before;
    for (const auto& run : a.figure.runs) for (const auto& r : run) before.emplace (r.hz, r.db);
    for (const auto& run : b.figure.runs)
        for (const auto& r : run)
            if (const auto same = before.find (r.hz); same != before.end()) out.difference.push_back ({ r.hz, r.db - same->second });
    if (out.difference.size() < 2) return {};
    out.lowest = out.highest = out.difference.front().db;
    for (const auto& r : out.difference) { out.lowest = std::min (out.lowest, r.db); out.highest = std::max (out.highest, r.db); }
    out.everyFrequency = a.figure.measured == a.figure.planned && b.figure.measured == b.figure.planned
                      && out.difference.size() == a.figure.planned && out.difference.size() == b.figure.planned;
    for (const auto kind : { Category::amplitude, Category::dynamics })
        out.missedLevels = out.missedLevels || compared.cards[static_cast<std::size_t> (kind)].unavailable > 0;
    // One tone's level response: the longest list among the tones that differ most.
    std::map<std::tuple<double, std::string, unsigned>, std::vector<LevelChange>> tones;
    for (const auto& row : compared.rows)
        if (row.key.category == Category::delay && row.key.unit == Unit::samples && std::isfinite (row.delta)
            && std::abs (row.delta) > std::abs (out.laterSamples)) out.laterSamples = row.delta;
    for (const auto& row : compared.rows)
        if (row.key.unit == Unit::dB && std::isfinite (row.delta))
        {
            out.unspoken = out.unspoken || std::abs (row.delta) >= 0.05;
            tones[{ row.key.hz, row.key.channel, row.key.recipe }].push_back (
                { row.key.measuredPreDbfs.value_or (row.key.level), row.a, row.b, row.delta });
        }
    double most = -1.;
    for (auto& [tone, list] : tones)
    {
        double peak = 0.;
        for (const auto& l : list) peak = std::max (peak, std::abs (l.delta));
        if (list.size() < 2 || peak < most - 0.05 || (peak <= most + 0.05 && list.size() <= out.levels.size())) continue;
        most = std::max (most, peak);
        out.toneHz = std::get<0> (tone);
        out.levels = list;
    }
    out.unspoken = out.unspoken && std::none_of (out.levels.begin(), out.levels.end(), [] (const auto& l) { return std::abs (l.delta) >= 0.05; });
    std::sort (out.levels.begin(), out.levels.end(), [] (const auto& x, const auto& y) { return x.input < y.input; });
    out.a = std::move (a);
    out.b = std::move (b);
    double high = 0., low = 0.;
    for (const bool second : { false, true })
        for (const auto& run : out.line (second)) for (const auto& r : run) { high = std::max (high, r.db); low = std::min (low, r.db); }
    out.top = response_hero::niceEdge (high);
    out.bottom = -response_hero::niceEdge (-low);
    out.top = std::max (out.top, -out.bottom / 3.);
    out.bottom = std::min (out.bottom, -out.top / 3.);
    return out;
}
inline juce::String comparedDb (double value, bool sign)
{
    const auto shown = display_decimal::rounded (sign ? value : std::abs (value), 2) + 0.0;
    return juce::String (sign && shown > 0. ? "+" : "") + display_number::fixed (shown, 2) + " dB";
}
// What the sweep says, in words. It claims every frequency only when each was measured in both.
inline juce::String matchingCurves (const CurvePair& p)
{
    return p.everyFrequency ? i18n::tr ("The frequency response curves match.")
                            : i18n::tr ("Where both were measured, the frequency response curves match.");
}
inline juce::String sweepSentence (const CurvePair& p)
{
    const auto* peak = p.largest();
    if (peak == nullptr) return {};
    if (p.byLevel())
    {
        const auto& level = *p.largestLevel();
        return (level.delta > 0.
            ? i18n::tr ("At %1 dBFS in, B is %2 louder than A at %3.")
            : i18n::tr ("At %1 dBFS in, B is %2 quieter than A at %3."))
            .replace ("%1", display_number::fixed (level.input, 1)).replace ("%2", comparedDb (level.delta, false))
            .replace ("%3", measuredPlaceText (p.toneHz))
            + (i18n::current() == i18n::Language::japanese ? "" : " ") + matchingCurves (p);
    }
    if (std::abs (peak->db) < 0.05 && p.unspoken) return matchingCurves (p);
    if (std::abs (peak->db) < 0.05 && p.missedLevels) // a gate can take a quiet tone away from one of them
        return matchingCurves (p) + (i18n::current() == i18n::Language::japanese ? "" : " ")
            + i18n::tr ("Some input levels could not be compared.");
    if (std::abs (peak->db) < 0.05)
        return p.everyFrequency ? i18n::tr ("No level difference: 0.0 dB at every frequency measured.")
                                : i18n::tr ("Where both were measured, A and B are 0.0 dB apart.");
    const bool up = peak->db > 0.;
    const auto amount = comparedDb (peak->db, false);
    if (p.flat() && p.everyFrequency)
        return (up ? i18n::tr ("At each frequency measured, B is %1 louder than A.")
                   : i18n::tr ("At each frequency measured, B is %1 quieter than A.")).replace ("%1", amount);
    // Where one of them has no reading the largest may be, so the place is named among the others.
    const auto among = p.everyFrequency ? juce::String()
        : i18n::tr ("Where both were measured:") + (i18n::current() == i18n::Language::japanese ? "" : " ");
    if (p.flat())
        return among + (up ? i18n::tr ("B is %1 louder than A.") : i18n::tr ("B is %1 quieter than A.")).replace ("%1", amount);
    const bool only = p.levelReadsMore();
    return among + (only ? (up ? i18n::tr ("Across frequency, the largest difference is at %1: B is %2 louder than A.")
                       : i18n::tr ("Across frequency, the largest difference is at %1: B is %2 quieter than A."))
                 : (up ? i18n::tr ("The largest difference is at %1: B is %2 louder than A.")
                       : i18n::tr ("The largest difference is at %1: B is %2 quieter than A.")))
        .replace ("%1", measuredPlaceText (peak->hz)).replace ("%2", amount);
}
// The delay belongs to no curve and no level, so it is said on its own.
inline juce::String delaySentence (const CurvePair& p)
{
    // Two readings good to about a sample each: under one and a half, their difference may be none.
    const bool whole = p.a.wholeDelay || p.b.wholeDelay;
    const auto shown = display_decimal::rounded (std::abs (p.laterSamples), 2);
    if (shown < (whole ? 1.5 : 0.05)) return {};
    return (p.laterSamples > 0. ? i18n::tr ("B is %1 samples later than A.") : i18n::tr ("B is %1 samples earlier than A."))
        .replace ("%1", signal_product::delayText (shown, whole).upToLastOccurrenceOf (" samples", false, false));
}
// The whole answer: the sweep, then the input level it does not speak for, then the delay.
inline juce::String comparisonSentence (const CurvePair& p)
{
    const juce::String space = i18n::current() == i18n::Language::japanese ? "" : " ";
    const auto said = sweepSentence (p);
    if (said.isEmpty()) return said;
    const auto sweep = sidedWords (said, p.a.figure.leftOnly || p.b.figure.leftOnly);
    const auto* level = p.otherLevel();
    const auto delay = delaySentence (p);
    const auto after = delay.isEmpty() ? delay : space + delay;
    if (level == nullptr) return sweep + after;
    return sweep + space
        + i18n::tr ("With input at %1 dBFS, the difference (B - A) at %2 is %3.")
            .replace ("%1", display_number::fixed (level->input, 1))
            .replace ("%2", measuredPlaceText (p.toneHz))
            .replace ("%3", comparedDb (level->delta, true)) + after;
}

class CurvesFigure final : public juce::Component
{
public:
    static constexpr int width = 640, height = 372;
    explicit CurvesFigure (CurvePair observed) : pair (std::move (observed))
    {
        setSize (width, height);
        setTitle (i18n::tr ("Compare AUTO results"));
        setDescription (comparisonSentence (pair));
    }
    const CurvePair& shown() const noexcept { return pair; }
    juce::Rectangle<float> plot() const noexcept
    {
        auto box = getLocalBounds();
        box.removeFromTop (34);
        box.removeFromBottom (pair.levels.size() >= 2 ? 88 : 24);
        box.removeFromLeft (46);
        box.removeFromRight (16);
        return box.toFloat();
    }
    Dot at (double x, double db) const noexcept
    {
        const auto area = plot();
        if (! pair.byLevel()) return response_hero::Plane { area, pair.top, pair.bottom }.at (x, db);
        const auto first = pair.levels.front().input, last = pair.levels.back().input;
        return { area.getX() + float ((x - first) / juce::jmax (0.001, last - first)) * area.getWidth(),
                 area.getY() + float ((pair.top - juce::jlimit (pair.bottom, pair.top, db)) / (pair.top - pair.bottom)) * area.getHeight() };
    }
    void paint (juce::Graphics& g) override
    {
        const auto area = plot();
        const auto below = juce::roundToInt (area.getBottom()) + 4;
        const auto column = [&] (double x, const juce::String& name) {
            const auto px = at (x, 0.).x;
            rule (g, { px, area.getY() }, { px, area.getBottom() }, grid.withAlpha (name.isNotEmpty() ? 0.8f : 0.38f), 0.8f);
            put (g, name, { juce::roundToInt (px) - 24, below, 48, 18 }, COL_TEXT_SECONDARY, 13.f, juce::Justification::centred);
        };
        if (pair.byLevel())
        {
            float free = -100.f;
            for (const auto& l : pair.levels)
            {
                const auto px = at (l.input, 0.).x;
                column (l.input, px - free >= 34.f ? whole (l.input) : juce::String());
                if (px - free >= 34.f) free = px;
            }
        }
        else
        {
            for (const int hz : { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 })
                column (hz, hz == 20 || hz == 100 ? juce::String (hz) : hz == 1000 || hz == 10000 || hz == 20000 ? juce::String (hz / 1000) + "k" : juce::String());
            put (g, "Hz", { juce::roundToInt (at (3000., 0.).x) - 24, below, 48, 18 }, COL_TEXT_SECONDARY, 13.f, juce::Justification::centred);
        }
        double step = 60.;
        for (const auto s : { 1., 2., 3., 6., 12., 24., 48. })
            if (s / (pair.top - pair.bottom) * area.getHeight() >= 34.f) { step = s; break; }
        for (auto db = std::ceil (pair.bottom / step) * step; db <= pair.top + 0.001; db += step)
        {
            const bool centre = std::abs (db) < 0.001;
            const auto y = area.getY() + float ((pair.top - db) / (pair.top - pair.bottom)) * area.getHeight();
            rule (g, { area.getX(), y }, { area.getRight(), y }, centre ? COL_FLORA.withAlpha (0.42f) : grid.withAlpha (0.6f), centre ? 1.1f : 0.8f);
            put (g, (db > 0.001 ? "+" : "") + display_number::fixed (centre ? 0. : db, 0), { 0, juce::roundToInt (y) - 9, 40, 18 },
                 centre ? COL_FLORA : COL_TEXT_SECONDARY, 13.f, juce::Justification::centredRight);
        }
        const auto a = dots (pair.line (false)), b = dots (pair.line (true));
        light (g, a, b);
        curve (g, a, before, 3.6f); // wider, so it still shows where B lies on it
        curve (g, b, COL_FLORA_BR, 2.0f);
        legend (g);
        largest (g, a, b);
        if (pair.levels.size() >= 2) levelRow (g);
    }

private:
    static inline const juce::Colour grid { 0xff453c30 }, before { 0xff968c80 }, between { 0xff69d9de };
    static void rule (juce::Graphics& g, Dot a, Dot b, juce::Colour ink, float width_)
    { g.setColour (ink); g.drawLine (a.x, a.y, b.x, b.y, width_); }
    static juce::Font font (float size) { return dialog::face (typography::TextRole::readout, size); }
    static void put (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> room, juce::Colour ink, float size, juce::Justification align)
    { g.setColour (ink); g.setFont (labelFont (font (size), font (size).getHeight())); text_style::drawText (g, text, room, align, false); }

    using Lines = std::vector<std::vector<Dot>>;
    static juce::String whole (double db) { return display_number::fixed (display_decimal::rounded (db, 0) + 0.0, 0); }
    juce::String tone() const { return measuredPlaceText (pair.toneHz); }
    Lines dots (const std::vector<std::vector<response_hero::Reading>>& runs) const
    {
        Lines out;
        for (const auto& run : runs)
        {
            out.emplace_back();
            for (const auto& r : run) out.back().push_back (at (r.hz, r.db));
        }
        return out;
    }
    static void curve (juce::Graphics& g, const Lines& lines, juce::Colour ink, float line)
    {
        for (const auto& run : lines)
        {
            g.setColour (ink);
            if (run.size() < 2) { g.fillEllipse (juce::Rectangle<float> (4.f, 4.f).withCentre (run.front())); continue; }
            const auto path = response_hero::smooth (run);
            const auto stroke = [&] (juce::Colour c, float w) { g.setColour (c); g.strokePath (path, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); };
            stroke (ink.withAlpha (0.08f), 11.f);
            stroke (ink.withAlpha (0.20f), 5.5f);
            stroke (ink, line);
        }
    }
    // The light between the curves, only when both are whole and share every column.
    static void light (juce::Graphics& g, const Lines& a, const Lines& b)
    {
        if (a.size() != 1 || b.size() != 1 || a.front().size() != b.front().size() || a.front().size() < 2) return;
        auto under = a.front();
        for (std::size_t i = 0; i < under.size(); ++i) if (std::abs (under[i].x - b.front()[i].x) > 0.01f) return;
        auto body = response_hero::smooth (b.front());
        std::reverse (under.begin(), under.end());
        for (auto& p : under) p.x = -p.x;
        auto back = response_hero::smooth (under); // drawn from the right, so its x runs backwards
        back.applyTransform (juce::AffineTransform::scale (-1.f, 1.f));
        body.lineTo (-under.front().x, under.front().y);
        juce::Path::Iterator i (back);
        while (i.next())
            if (i.elementType == juce::Path::Iterator::cubicTo) body.cubicTo (i.x1, i.y1, i.x2, i.y2, i.x3, i.y3);
        body.closeSubPath();
        g.setColour (between.withAlpha (0.20f));
        g.fillPath (body);
    }
    void legend (juce::Graphics& g) const
    {
        int x = 46;
        const auto item = [&] (const juce::String& name, juce::Colour ink, bool filled) {
            g.setColour (ink.withAlpha (filled ? 0.45f : 1.f));
            g.fillRoundedRectangle (juce::Rectangle<float> (float (x), filled ? 7.f : 12.f, 22.f, filled ? 13.f : 3.f), 1.5f);
            const auto wide = juce::roundToInt (std::ceil (text_style::shownWidth (font (15.f), name))) + 6;
            put (g, name, { x + 29, 2, wide, 24 }, ink, 15.f, juce::Justification::centredLeft);
            x += 29 + wide + 22;
        };
        item (i18n::tr ("A  kept result"), before, false);
        item (i18n::tr ("B  this result"), COL_FLORA_BR, false);
        item (juce::String::fromUTF8 (u8"B − A"), between, true);
        put (g, (pair.byLevel() ? tone() + "  " : juce::String()) + i18n::tr ("Level change (dB)"), { width - 236, 2, 220, 24 },
               COL_TEXT_SECONDARY, 13.f, juce::Justification::centredRight);
    }
    // The one number, beside the place that owns it (the middle of a flat difference), clear of both curves.
    void largest (juce::Graphics& g, const Lines& a, const Lines& b) const
    {
        const auto* peak = pair.largest();
        const auto* level = pair.largestLevel();
        const bool byLevel = pair.byLevel();
        if (peak == nullptr || (! byLevel && std::abs (peak->db) < 0.05)) return;
        const auto owner = byLevel ? level->input : pair.flat() ? 1000. : peak->hz;
        const auto amount = byLevel ? level->delta : peak->db;
        double low = 0., best = 1.e9, x = owner;
        const auto from = pair.line (false);
        for (const auto& run : from) for (const auto& r : run)
            if (const auto away = std::abs (at (r.hz, 0.).x - at (owner, 0.).x); double (away) < best) { best = away; low = r.db; x = r.hz; }
        const auto start = at (x, low), end = at (x, low + amount);
        rule (g, start, end, between, 1.6f);
        const auto text = comparedDb (amount, true);
        const auto wide = std::ceil (text_style::shownWidth (font (24.f), text)) + 6.f;
        const auto area = plot().reduced (2.f);
        const auto centred = juce::jlimit (area.getX(), area.getRight() - wide, start.x - wide * 0.5f);
        const auto zero = at (x, 0.).y;
        const auto clear = [&] (const juce::Rectangle<float>& box) {
            const auto kept = box.expanded (3.f);
            if (! area.contains (box) || (zero > kept.getY() + 5.f && zero < kept.getBottom() - 5.f)) return false;
            for (const auto* lines : { &a, &b }) for (const auto& run : *lines)
                for (std::size_t i = 1; i < run.size(); ++i) for (int step = 0; step <= 16; ++step)
                    if (kept.contains (run[i - 1] + (run[i] - run[i - 1]) * (float (step) / 16.f))) return false;
            return true;
        };
        std::vector<juce::Rectangle<float>> places;
        const auto middle = (start.y + end.y) * 0.5f - 15.f;
        for (const auto left : { start.x + 12.f, start.x - 12.f - wide }) places.push_back ({ left, middle, wide, 30.f });
        for (float away = 8.f; away <= 120.f; away += 6.f)
            for (const auto top : { std::min (start.y, end.y) - away - 30.f, std::max (start.y, end.y) + away })
                places.push_back ({ centred, top, wide, 30.f });
        auto room = places[start.x > area.getCentreX() ? 1 : 0].constrainedWithin (area);
        for (const auto& place : places) if (clear (place)) { room = place; break; }
        put (g, text, room.getSmallestIntegerContainer(), between, 24.f, juce::Justification::centred);
    }
    void levelRow (juce::Graphics& g) const
    {
        const int top = getHeight() - 58, name = 150;
        g.setColour (grid);
        g.drawHorizontalLine (top - 5, 0.f, float (width));
        put (g, tone() + "  " + i18n::tr ("Input (dBFS)"), { 0, top, name, 24 }, COL_TEXT_SECONDARY, 13.f, juce::Justification::centredLeft);
        put (g, i18n::tr ("B - A (dB)").replace (" - ", juce::String::fromUTF8 (u8" − ")), { 0, top + 25, name, 28 }, between, 15.f, juce::Justification::centredLeft);
        const auto columns = pair.rowLevels();
        const auto cell = float (width - name) / float (columns.size());
        for (std::size_t i = 0; i < columns.size(); ++i)
        {
            const auto& l = *columns[i];
            const auto x = juce::roundToInt (float (name) + cell * float (i));
            const auto shown = display_decimal::rounded (l.delta, 2) + 0.0;
            put (g, whole (l.input), { x, top, juce::roundToInt (cell), 24 }, COL_TEXT_SECONDARY, 13.f, juce::Justification::centred);
            put (g, juce::String (shown > 0. ? "+" : "") + display_number::fixed (shown, 2), { x, top + 25, juce::roundToInt (cell), 28 }, COL_NORMAL, 16.f, juce::Justification::centred);
        }
    }
    const CurvePair pair;
};

// The sentence, the figure and Close, inside the plug-in's own picture like every other Hypha window.
class CurvesWindow final : public dialog::Window
{
public:
    CurvesWindow (CurvePair pair, juce::Component& owner)
        : dialog::Window (i18n::tr ("Compare AUTO results"), comparisonSentence (pair), &owner), figure (std::move (pair))
    {
        addCustomComponent (&figure);
        add (i18n::tr ("Close"), 0, dialog::Kind::primary, juce::KeyPress (juce::KeyPress::returnKey), juce::KeyPress (juce::KeyPress::escapeKey));
        // An answer of many lines takes its room from the figure, never from the 900 x 600 picture around it.
        if (const auto over = getHeight() - tallest; over > 0)
        {
            figure.setSize (CurvesFigure::width, CurvesFigure::height - over);
            lookAndFeelChanged(); // lays the window out again
        }
        dialog::centre (*this, owner);
    }
    ~CurvesWindow() override { removeCustomComponent (1); }
    const CurvesFigure& shownFigure() const noexcept { return figure; }
    static constexpr int tallest = 588;
private:
    CurvesFigure figure;
};
}
