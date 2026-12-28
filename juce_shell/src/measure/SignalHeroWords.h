#pragma once
// What a finished SIGNAL result can truthfully say about its own measured points.
// Words only: nothing here measures, stores or judges. A missing value is never
// filled in, and a claim about "every frequency" needs every frequency.
#include "MeasureFrequencyText.h"
#include "../HyphaLanguage.h"
#include "../signal/ProductSignalTypes.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace hypha::measure_face::signal_hero
{
inline bool japanese() noexcept { return i18n::current() == i18n::Language::japanese; }
inline juce::String say (const char* jp, const char* en)
{ return japanese() ? juce::String::fromUTF8 (jp) : juce::String::fromUTF8 (en); }
inline juce::String dash() { return juce::String::fromUTF8 (u8"—"); }
inline juce::String decimal (double value, int digits) { return display_number::fixed (value, digits); }
inline juce::String signedDb (double value)
{
    const auto text = decimal (value, 2);
    return (value > 0. && text.getDoubleValue() != 0. ? "+" : "") + text + " dB";
}
inline bool finite (const std::optional<double>& v) noexcept { return v && std::isfinite (*v) && std::abs (*v) < 1.e12; }
// An upper bound is written as one, never as the value itself.
inline juce::String within (const juce::String& bound)
{ return japanese() ? bound + juce::String::fromUTF8 (u8" 以内") : "within " + bound; }
struct Sentence { juce::String text; bool reason {}; }; // reason: why there is no answer

// ---- RESPONSE (sweep, pink) ----
struct At { double hz {}, db {}; };
struct Response
{
    std::vector<std::vector<At>> runs; // a point not measured ends a run
    std::optional<At> peak, near1k;
    std::size_t measured {}, planned {};
    double low {}, high {}, first {}, last {};
    bool every() const noexcept { return measured > 0 && measured == planned; }
    bool flat() const noexcept { return every() && high - low < 0.05; }
};
inline Response response (const ResultSeries& series)
{
    Response r;
    bool gap = true;
    const auto fromCentre = [] (double hz) { return std::abs (std::log2 (hz / 1000.)); };
    for (const auto& b : series.bins)
    {
        ++r.planned;
        if (! (b.coherent && b.missingReason.isEmpty() && finite (b.post) && b.x >= 20. && b.x <= 20000.)) { gap = true; continue; }
        const At p { b.x, *b.post };
        if (gap) r.runs.emplace_back();
        gap = false;
        r.runs.back().push_back (p);
        if (r.measured++ == 0) { r.first = r.last = p.hz; r.low = r.high = p.db; }
        r.last = p.hz; r.low = std::min (r.low, p.db); r.high = std::max (r.high, p.db);
        if (! r.peak || std::abs (p.db) > std::abs (r.peak->db)) r.peak = p;
        if (! r.near1k || fromCentre (p.hz) < fromCentre (r.near1k->hz)) r.near1k = p;
    }
    return r;
}
// A point further than a sixth of an octave from 1 kHz does not speak for it.
inline bool isNear1k (double hz) noexcept { return hz > 0. && std::abs (std::log2 (hz / 1000.)) <= 1. / 6.; }
// The place of a change, as the QUICK figure says it.
inline juce::String placeText (double hz) { return measuredPlaceText (hz); }
inline Sentence responseSentence (const Response& r, bool pink)
{
    if (! r.peak) return { say (u8"測定できた周波数がないので、答えは出せません。", "No frequency was measured, so there is no answer."), true };
    const bool level = std::abs (r.peak->db) < 0.05;
    if (level && ! r.every())
        return { say (u8"測定できた範囲では変化がありません。測定できなかった周波数があります。",
                      "No change where measured; some frequencies were not measured."), true };
    // A lead is written only when part of the range is missing.
    juce::String text;
    if (level) text = say (u8"測定したすべての周波数で 0.0 dB。", "0.0 dB at every frequency measured.");
    else if (r.flat())
        text = japanese() ? say (u8"測定したすべての周波数で ", "") + signedDb (r.peak->db) + say (u8"。", "")
                          : signedDb (r.peak->db) + " at every frequency measured.";
    else
        text = japanese() ? (r.every() ? juce::String() : say (u8"測定できた範囲で、", "")) + say (u8"変化が最も大きいのは ", "")
                                + placeText (r.peak->hz) + say (u8" で ", "") + signedDb (r.peak->db) + say (u8"。", "")
                          : juce::String (r.every() ? "Largest change: " : "Largest measured change: ")
                                + signedDb (r.peak->db) + " at " + placeText (r.peak->hz) + ".";
    if (pink) text = say (u8"ピンクノイズで測定すると、", "With pink noise: ") + text;
    return { text, false };
}

// ---- HARMONICS ----
struct Harmonic { int order {}; double hz {}; std::optional<double> dbc; };
struct Distortion
{
    juce::String value, low; // "−80.22 dB"; low only for a range
    bool belowLimit {}, noise {}; // at or below the limit; THD+N
    bool known() const noexcept { return value.isNotEmpty(); }
};
// The worker's own line: "THD -80.22 dB 20 Hz - 20.0 kHz", a range, or the limit.
inline Distortion distortion (const juce::String& status)
{
    Distortion d;
    d.noise = status.startsWith ("THD+N ");
    if (! d.noise && ! status.startsWith ("THD ")) return d;
    const auto rest = status.fromFirstOccurrenceOf (" ", false, false);
    const auto unit = rest.indexOf (" dB");
    if (unit <= 0) return d;
    auto number = rest.substring (0, unit).trim();
    const bool atMost = number.startsWith (juce::String::fromUTF8 (u8"≤"));
    if (atMost) number = number.substring (1).trim();
    d.belowLimit = atMost || rest.substring (unit + 3).trimStart().startsWith (juce::String::fromUTF8 (u8"以下"));
    const auto shown = [] (const juce::String& s) { return display_number::withMinus (s.trim()); };
    if (number.contains (" ... "))
    {
        d.low = shown (number.upToFirstOccurrenceOf (" ... ", false, false));
        number = number.fromFirstOccurrenceOf (" ... ", false, false);
    }
    if (number.containsOnly ("0123456789.-") && number.containsAnyOf ("0123456789")) d.value = shown (number) + " dB";
    return d;
}
struct Harmonics
{
    std::vector<Harmonic> bars;
    std::optional<Harmonic> largest;
    std::size_t measured {};
    Distortion total;
};
inline Harmonics harmonics (const ResultSeries& series, double fundamental, const juce::String& status)
{
    Harmonics h;
    h.total = distortion (status);
    if (! std::isfinite (fundamental) || fundamental <= 0.) return h;
    for (const auto& b : series.bins)
    {
        const auto n = b.x / fundamental;
        if (! std::isfinite (n) || n < 1.5 || n > 193.5 || std::abs (n - std::round (n)) > 1.e-6) continue;
        Harmonic bar { int (std::lround (n)), b.x, {} };
        // Below the limit of measurement there is no pillar to stand.
        if (! h.total.belowLimit && b.coherent && finite (b.post)) bar.dbc = b.post;
        if (bar.dbc)
        {
            ++h.measured;
            if (! h.largest || *bar.dbc > *h.largest->dbc) h.largest = bar;
        }
        h.bars.push_back (bar);
    }
    return h;
}
// The orders that have no value, as "3, 15-24": shown beside the figure, never filled in.
inline juce::String missingOrders (const Harmonics& h)
{
    if (h.measured == 0 || h.measured == h.bars.size()) return {};
    juce::StringArray parts;
    const auto join = say (u8"〜", "-");
    for (std::size_t i = 0; i < h.bars.size(); ++i)
    {
        if (h.bars[i].dbc) continue;
        auto last = i;
        while (last + 1 < h.bars.size() && ! h.bars[last + 1].dbc && h.bars[last + 1].order == h.bars[last].order + 1) ++last;
        if (last >= i + 2) { parts.add (juce::String (h.bars[i].order) + join + juce::String (h.bars[last].order)); i = last; }
        else parts.add (juce::String (h.bars[i].order));
    }
    const auto list = parts.joinIntoString (say (u8"・", ", "));
    return japanese() ? say (u8"測定できなかった倍音：", "") + list + say (u8" 次", "") : "Harmonics not measured: " + list;
}
inline juce::String ordinal (int n)
{
    const auto tail = n % 100 >= 11 && n % 100 <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
    return juce::String (n) + tail;
}
inline Sentence harmonicSentence (const Harmonics& h)
{
    const auto name = h.total.noise ? say (u8"歪みとノイズ", "Distortion and noise") : say (u8"歪み", "Distortion");
    if (h.total.belowLimit && h.total.known())
        return { japanese() ? name + say (u8"は測定限界（", "") + h.total.value + say (u8"）未満です。", "")
                            : name + " is below the limit of measurement (" + h.total.value + ").", false };
    juce::String text;
    if (h.total.known())
    {
        const auto value = h.total.low.isEmpty() ? h.total.value
            : h.total.low + say (u8"〜", " to ") + h.total.value;
        text = japanese() ? name + say (u8"は ", "") + value + say (u8"。", "") : name + " " + value + ". ";
    }
    if (h.largest)
    {
        const bool all = h.measured == h.bars.size();
        if (japanese())
            text << say (all ? u8"最大は " : u8"測定できた中で最大は ", "")
                 << h.largest->order << say (u8" 次の倍音。", "");
        else
            text << (all ? "The largest harmonic is the " : "The largest measured harmonic is the ") << ordinal (h.largest->order) << ".";
    }
    if (text.isEmpty())
        return { say (u8"測定できた倍音がないので、答えは出せません。", "No harmonic was measured, so there is no answer."), true };
    return { text.trimEnd(), ! h.largest && ! h.total.known() };
}
}
