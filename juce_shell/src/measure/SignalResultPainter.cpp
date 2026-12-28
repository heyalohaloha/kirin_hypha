// Included by HyphaMeasurePainter.cpp. Conversion is for display only.
#include "MeasureFrequencyText.h"
#include "MeasuredChannel.h"
#include "../HyphaCurveRuns.h"
#include "SignalTimeWords.h"
#include "MeasureLayout.h"
#include "MeasureLoadCaption.h"
#include "MeasureLoadProof.h"
#include "../HyphaDisplayDecimal.h"
#include "../signal/AutoCpuWindowCount.h"
namespace hypha::measure_face {
// Blocks behind the processing time, as the measuring side counted them: figure and list alike.
inline unsigned loadObservedBlocks (const ResultSeries& series) noexcept
{
    return series.blocks > signal_product::autoCpuWarmupBlocks ? series.blocks - signal_product::autoCpuWarmupBlocks : 0u;
}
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
bool plottableBin (const SampleBin& p, bool linear, bool stems)
{
    return inRange (p, linear || stems) && (! stems || p.x > 0.);
}
bool hasPlottableDelta (const ResultSeries& s, bool linear, bool stems)
{
    return std::any_of (s.bins.begin(), s.bins.end(), [=] (const SampleBin& p) {
        return plottableBin (p, linear, stems) && validValue (p.delta);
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
        std::vector<juce::Point<float>> top { *first };
        float right = first->x;
        while (n < s.bins.size())
        {
            const auto next = point (s.bins[n]);
            if (! next || next->x <= right) break;
            top.push_back (*next); right = next->x; ++n;
        }
        if (right <= first->x) continue;
        juce::Path area;
        area.startNewSubPath (first->x, zero); area.lineTo (*first);
        monotone_curve::appendThrough (area, top);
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
    return measuredFrequencyText (hz, true);
}
#include "SignalSeriesKind.h"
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
        if (! plottableBin (p, scale.linear, stems)) continue;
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
    // A flat dB response: ticks finer than the printed 0.001 dB read "0.0000…" and are cut.
    if (series.unit == "dB" && ! level) { scale.absolute = std::max (scale.absolute, .03); scale.change = std::max (scale.change, .03); }
    if (sharedAbs > 0.) scale.absolute = sharedAbs;
    if (sharedDelta > 0.) scale.change = sharedDelta;
    const auto box = scale.axes;
    const bool deltaVisible = hasPlottableDelta (series, scale.linear, stems);
    const auto mark = [] (double step, int i) {
        return number (step * i, juce::jlimit (0, 7, 1 - int (std::floor (std::log10 (step)))));
    };
    for (int i = -3; i <= 3; ++i)
    {
        const auto y = scale.y (double (i), 3.);
        line (g, { float (box.getX()), y }, { float (box.getRight()), y }, i == 0 ? muted : grid);
        if (deltaVisible) faceLabel (g, c, (i > 0 ? "+" : "") + mark (scale.change / 3., i), { area.getX(), int (y) - 10, 55, 20 },
               cyan, 13, juce::Justification::centredRight);
        const auto absoluteLabel = level ? number (topDb - (3. - i) * (scale.absolute + topDb) / 6., 0)
                                        : (i > 0 && series.metric == Metric::responseDb && isTransferSeries (series) ? "+" : "") + mark (scale.absolute / 3., i);
        faceLabel (g, c, absoluteLabel, { box.getRight() + 5, int (y) - 10, 55, 20 }, gold, 13);
    }
    // Name each axis above its numbers, so the colours are not the only key.
    if (deltaVisible)
        faceLabel (g, c, juce::String::fromUTF8 (u8"Δ ") + (level ? juce::String ("dB")
                   : series.metric == Metric::phaseRad ? juce::String::fromUTF8 (u8"°") : series.unit),
                   { area.getX() + 8, area.getY() + 2, 100, 20 }, cyan, 13);
    if (! isStatic)
    {
        const bool hasPre = std::any_of (series.bins.begin(), series.bins.end(),
                                         [] (const SampleBin& p) { return validValue (p.pre); });
        faceLabel (g, c, juce::String::fromUTF8 (hasPre ? u8"PRE・POST " : isTransferSeries (series) ? "POST / PRE " : "POST ")
                   + (series.metric == Metric::phaseRad ? juce::String::fromUTF8 (u8"°") : series.unit),
                   { area.getRight() - 168, area.getY() + 2, 160, 20 }, gold, 13, juce::Justification::centredRight);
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
            if (x < end || ! plottableBin (bin, scale.linear, stems)) continue;
            faceLabel (g, c, stemHz (bin.x), { x - 31, box.getBottom() + 3, 62, 20 },
                       muted, 13, juce::Justification::centred);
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
            faceLabel (g, c, number (at, isStatic ? 0 : 2) + (i == ticks ? xUnit : ""), { int (x) - 43, box.getBottom() + 3, 86, 20 },
                       muted, 13, juce::Justification::centred);
        }
    }
    else
    {
        std::vector<juce::Range<int>> taken; // the ends first; a crowded inner name is left out
        for (const auto hz : { 20, 20000, 1000, 100, 10000 })
        {
            const auto x = scale.x (hz);
            line (g, { x, float (box.getY()) }, { x, float (box.getBottom()) }, grid);
            const auto name = hz < 1000 ? juce::String (hz) : juce::String (hz / 1000) + (hz == 20000 ? "k Hz" : "k");
            const juce::Range<int> room (int (x) - 27, int (x) + 27);
            if (std::any_of (taken.begin(), taken.end(), [&] (auto other) { return other.intersects (room); })) continue;
            taken.push_back (room);
            faceLabel (g, c, name, { room.getStart(), box.getBottom() + 3, 54, 20 }, muted, 13, juce::Justification::centred);
        }
    }
    const auto draw = [&] (auto member, double extent, juce::Colour ink, float thickness, bool fill) {
        std::optional<Dot> last;
        const auto baseline = scale.y (0., extent);
        for (const auto& p : series.bins)
        {
            const auto& v = p.*member;
            if (! plottableBin (p, scale.linear, stems) || ! validValue (v)) { last.reset(); continue; }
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
            else
            {   // A point with no line to the next must be seen on the zero line: a dot, a ring for Δ.
                const auto at = std::size_t (&p - series.bins.data()) + 1;
                const bool alone = at >= series.bins.size() || ! plottableBin (series.bins[at], scale.linear, stems)
                    || ! validValue (series.bins[at].*member);
                const auto r = ! alone ? 1.f : thickness * (fill ? 3.f : 1.5f); g.setColour (ink); g.fillEllipse (here.x - r, here.y - r, 2.f * r, 2.f * r);
            }
            last = here;
        }
    };
    if (! stems) deltaWash (g, series, scale.y (0., scale.change), [&] (const SampleBin& p) -> std::optional<Dot> {
        if (! plottableBin (p, scale.linear, stems) || ! validValue (p.delta)) return std::nullopt;
        return Dot { scale.x (p.x), scale.y (*p.delta * unit, scale.change) };
    });
    draw (&SampleBin::delta, scale.change, cyan, 1.4f, true);
    draw (&SampleBin::pre, scale.absolute, pre, 1.25f, false);
    draw (&SampleBin::post, scale.absolute, gold, 2.f, false);
}
#include "SignalComparisonPainter.h"
bool measuredLoad (juce::Graphics& g, const presentation::Context& c,
                   const SignalSnapshot& snap, const MeasureLayout& layout)
{
    auto head = layout.header;
    const auto title = i18n::tr ("PRE to POST time");
    const auto compact = i18n::tr ("PRE to POST (ms)");
    const auto titleFont = labelFont (labelFont (c, typography::TextRole::readout,
                                               typography::Composition::visualization), 16.f);
    const auto titleWidth = [&] (const juce::String& text)
    {
        return static_cast<int> (std::ceil (text_style::shownWidth (titleFont, displaySigns (text)))) + 12;
    };
    const auto heading = titleWidth (title) <= head.getWidth() / 2 ? title : compact;
    const auto headWidth = juce::jmin (head.getWidth(), titleWidth (heading));
    label (g, c, heading, head.removeFromLeft (headWidth), gold, 16);
    const auto& plan = snap.selection;
    surface (g, layout.main);
    const auto box = layout.main.reduced (38, 24);
    const auto missing = juce::String::fromUTF8 (u8"—");
    const auto invalid = [&] { label (g, c, i18n::tr("PRE and POST ran separately, so the time cannot be compared."), box, muted, 17, juce::Justification::centred); return true; };
    if (snap.results.size() != 2 || ! plan.locked || plan.recipeCode != 44 || plan.family != "CPU" || plan.repeats != 3
        || plan.segments.size() != 1 || plan.segments.front().wave != Wave::pink) return invalid();
    const auto& a = snap.results[snap.results.front().reference == "P50" ? 0 : 1];
    const auto& b = snap.results[snap.results.front().reference == "P50" ? 1 : 0];
    if (a.reference != "P50" || b.reference != "P99" || ! a.matches (snap.selection) || ! b.matches (snap.selection)
        || ! a.supportsPlot() || ! b.supportsPlot() || a.metric != b.metric || a.trial != b.trial
        || a.revision != b.revision || a.focus != b.focus || a.bins.size() != b.bins.size() || a.focus >= a.bins.size()) return invalid();
    if (box.getHeight() < 32 || a.bins.size() > static_cast<std::size_t> (box.getHeight() / 32)) // room, not the measurement
    { label (g, c, i18n::tr ("The figure does not fit here. Enlarge the window."), box, muted, 17, juce::Justification::centred); return true; }
    const auto valid = [] (const SampleBin& low, const SampleBin& high) {
        return inRange (low, true) && inRange (high, true) && validValue (low.post)
            && validValue (high.post) && *low.post > 0. && *low.post <= *high.post;
    };
    const auto budget = [&] (double n) { return 1000. * n / snap.selection.sampleRate; };
    double limit {}, previous {};
    bool hasObservedTime = false;
    for (std::size_t i = 0; i < a.bins.size(); ++i)
    {
        const auto& med = a.bins[i]; const auto& peak = b.bins[i];
        if (! std::isfinite (med.x) || med.x <= previous || med.x > 1.e8 || med.x != peak.x || std::floor (med.x) != med.x)
            return invalid();
        previous = med.x;
        limit = std::max (limit, budget (med.x));
        if (valid (med, peak))
        {
            limit = std::max (limit, *peak.post);
            hasObservedTime = true;
        }
    }
    const auto observed = loadObservedBlocks (a);
    const auto tail = i18n::tr(loadTailIsP99(observed) ? "P99" : "Longest");
    const auto longCaption = i18n::tr ("May include waits and other tracks.");
    const auto shortCaption = i18n::tr ("PRE to POST time");
    const auto detailFont = labelFont (titleFont, 14.f);
    const auto width = [&] (const juce::String& text)
    {
        return text_style::shownWidth (detailFont, displaySigns (text));
    };
    const auto caption = measureLoadCaption (hasObservedTime, head.getWidth(), width (longCaption), width (shortCaption));
    if (caption != MeasureLoadCaption::none)
        label (g, c, caption == MeasureLoadCaption::full ? longCaption : shortCaption, head, muted, 14);
    else if (const auto context = i18n::tr (measureLoadFallbackKey (hasObservedTime)); width (context) <= head.getWidth())
        label (g, c, context, head, muted, 14);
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
        // The device buffer is named beside the block only when they differ.
        const bool sameAsDevice = med.x == snap.selection.buffer;
        label (g, c, sameAsDevice ? "BUFFER " + block
                : "BLOCK " + block + " / BUFFER " + juce::String (snap.selection.buffer),
            { box.getX(), y, sameAsDevice ? 131 : 190, 16 }, muted, 12);
        const float base = float (y + height - 5);
        line (g, { x (0.), base }, { x (limit), base }, grid, 1.f);
        line (g, { x (ms), base }, { x (ms), float (y + 17) }, muted, 1.f);
        const auto ok = loadReportable(observed) && valid (med, peak);
        if (ok)
        {
            line (g, { x (0.), base - 3 }, { x (*peak.post), base - 3 }, cyan, 3.f);
            line (g, { x (0.), base - 8 }, { x (*med.post), base - 8 }, gold, 3.f);
        }
        const auto peakPercent=ok?elapsedBlockPercent(*peak.post,med.x,snap.selection.sampleRate):std::nullopt;
        const auto medianPercent=ok?elapsedBlockPercent(*med.post,med.x,snap.selection.sampleRate):std::nullopt;
        const auto pct = peakPercent ? number (*peakPercent, 1) + "%" : missing;
        const auto both = ok ? number (*med.post, 2) + " / " + number (*peak.post, 2) : missing;
        const auto medianPct = medianPercent ? number (*medianPercent, 1) + "%" : missing;
        const auto stats = (count <= 3 ? juce::String() : both + " ms   ") + "P50  " + medianPct + "    " + tail + "  " + pct;
        const int statsFrom = sameAsDevice ? 114 : 196;
        label (g, c, stats, { box.getX() + statsFrom, y, box.getWidth() - statsFrom, 16 }, cyan, 12, juce::Justification::centredRight);
        if (count <= 3)
        {
            card (g, c, layout.row (2 * i, count * 2), block + "  P50 / " + tail, both);
            card (g, c, layout.row (2 * i + 1, count * 2), block + "  BUDGET", number (ms, 2) + " ms");
        }
        else if (std::size_t (i) == a.focus)
        {
            card (g, c, layout.row (0, 3), block + "  P50 / " + tail, both);
            card (g, c, layout.row (1, 3), "BUDGET", number (ms, 2) + " ms");
            card (g, c, layout.row (2, 3), tail, pct);
        }
    }
    auto key = layout.controls;
    label (g, c, "P50   median", key.removeFromLeft (145), gold, 14);
    label (g, c, tail, key.removeFromLeft (130), cyan, 14);
    label (g, c, "BUDGET   /   ms", key, muted, 14);
    return true;
}
#include "SignalResponseHero.h"
#include "SignalTimeHero.h"
#include "SignalHarmonicHero.h"
#include "SignalImpulseHero.h"
#include "SignalMapPainter.cpp"
#include "SignalGridPainter.cpp"
#include "SignalPointReadings.h"
}
bool paintSeries (juce::Graphics& g, const presentation::Context& c, const SignalSnapshot& snap,
                  const MeasureLayout& whole)
{
    using namespace plot;
    // 下の段の右には、重ねて置く PLAN の釦（頁がある時は頁の釦も）がある。凡例と読み値はその左に描く。
    auto layout = whole;
    layout.controls.removeFromRight (snap.hasPages() ? 216 : 112);   // 釦は 106 px（MeasurePlanControlsLayout）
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
        if (! snap.hasPhasePair()) { label (g, c, juce::String::fromUTF8 (u8"A/B    —"), head, muted, 16); return true; }
        label (g, c, juce::String::fromUTF8 (u8"PHASE  ·  A/B  ·  °"), head.removeFromLeft (180), gold, 16);
        label (g, c, juce::String::fromUTF8 (u8"Δ  POST − PRE"), head.removeFromRight (layout.rail.getWidth()), cyan, 14);
        label (g, c, s.reference + "  " + s.band, head, muted, 13, juce::Justification::centred);
        comparison (g, c, snap, layout);
        return true;
    }
    // A finished result answers in one sentence over its own figure.
    const bool left = juce::String (measuredChannel (plan.recipeCode, plan.measuredChannels)) == "L";
    if (s.metric == Metric::responseDb && (plan.recipeCode == 23 || plan.recipeCode == 13))
        return paintResponseSignal (g, c, s, layout, plan.recipeCode == 13, left);
    if (s.metric == Metric::envelopeDb && plan.recipeCode == 21) return paintEnvelopeSignal (g, c, s, layout, left);
    if (s.metric == Metric::impulse && plan.recipeCode == 19) return paintStepSignal (g, c, s, layout, plan.sampleRate, left);
    if (s.metric == Metric::impulse && plan.recipeCode == 23) return paintImpulseSignal (g, c, s, layout, plan.sampleRate, left);
    if (s.metric == Metric::harmonicDbc && s.band == "HARMONICS"
        && (plan.recipeCode == 27 || plan.recipeCode == 28 || plan.recipeCode == 30))
        return paintHarmonicSignal (g, c, s, layout, plan.segments[plan.focus].hz, snap.status, left);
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
    // The heading already says harmonics; the Japanese line names only what they are read against.
    auto legend = s.reference == "POST / FUNDAMENTAL" && i18n::current() == i18n::Language::japanese
                ? juce::String::fromUTF8 (u8"基本波に対する POST") : s.reference + "  " + s.band;
    const double upperHz = std::min (20000., snap.selection.sampleRate * 0.5);
    if (s.reference == "POST / PRE" && s.band == "LEVEL x FREQ")
        legend = i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"PREに対するPOSTのレベル・周波数") : juce::String::fromUTF8 ("POST relative to PRE · Level and frequency");
    if (harmonic && s.reference == "THD" && s.band == "LEVEL x FREQ")
        legend += juce::String::fromUTF8 (u8"    ≤ ") + number (upperHz, upperHz == std::floor (upperHz) ? 0 : 1) + " Hz";
    label (g, c, legend, head, muted, 13, juce::Justification::centred);
    frequencyCurve (g, c, s, layout.main);
    paintPointReadings (g, c, s, layout, { linear, stems, factor, shown, deltaUnit, xUnit });
    return true;
}
}
