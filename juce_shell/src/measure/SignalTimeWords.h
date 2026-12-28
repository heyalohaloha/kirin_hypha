#pragma once
// The same rule for results read over time (attack/release, step, impulse):
// only the saved times speak; a bound stays a bound.
#include "SignalHeroWords.h"

namespace hypha::measure_face::signal_hero
{
inline juce::String milliseconds (double ms)
{ return decimal (ms, ms >= 100. ? 0 : ms >= 10. ? 1 : 2) + " ms"; }
// A time as the result wrote it: "3.479", "<0.1" or nothing.
struct Time
{
    double ms {};
    bool bound {}, known {};
    juce::String text() const
    {
        if (! known) return dash();
        return bound ? within (decimal (ms, ms < 0.01 ? 3 : ms < 1. ? 1 : 2) + " ms") : milliseconds (ms);
    }
};
inline Time time (juce::String raw)
{
    Time t;
    raw = raw.trim();
    if (raw.endsWith ("ms")) raw = raw.dropLastCharacters (2).trim();
    t.bound = raw.startsWithChar ('<');
    if (t.bound) raw = raw.substring (1);
    if (raw.isEmpty() || ! raw.containsOnly ("0123456789.")) return {};
    t.ms = raw.getDoubleValue();
    t.known = std::isfinite (t.ms) && t.ms >= 0.;
    return t;
}

// "3.48 ms で" but "1 ms 以内で": the space belongs to the unit only.
inline juce::String thenJapanese (const Time& t) { return t.text() + (t.bound ? "" : " "); }

// A time below one sample of this take is not a number the take can give.
inline bool underOneSample (const Time& t, double sampleRate) noexcept
{ return t.known && sampleRate > 0. && t.ms < 1000. / sampleRate; }
inline juce::String oneSample() { return say (u8"1 サンプル以内", "within 1 sample"); }

// ---- ATTACK / RELEASE: two levels over time ----
struct Envelope
{
    Time attack, attackWide, release, releaseWide; // 63 % and 10-90 %
    std::size_t measured {}, planned {};
    std::optional<double> widest; // returned minus sent, furthest from zero
    bool every() const noexcept { return measured > 0 && measured == planned; }
    bool same() const noexcept { return every() && std::abs (*widest) < 0.05; }
};
inline Envelope envelope (const ResultSeries& s)
{
    Envelope e;
    for (const auto& b : s.bins)
    {
        ++e.planned;
        if (! (b.coherent && finite (b.pre) && finite (b.post))) continue;
        ++e.measured;
        const auto change = *b.post - *b.pre;
        if (! e.widest || std::abs (change) > std::abs (*e.widest)) e.widest = change;
    }
    // "L MED3 63/10-90% A0.6/3.7 R542/584ms"
    const auto words = s.band.fromFirstOccurrenceOf (" 63/10-90% A", false, false);
    if (words.isNotEmpty())
    {
        const auto a = words.upToFirstOccurrenceOf (" R", false, false);
        const auto r = words.fromFirstOccurrenceOf (" R", false, false);
        e.attack = time (a.upToFirstOccurrenceOf ("/", false, false));
        e.attackWide = time (a.fromFirstOccurrenceOf ("/", false, false));
        e.release = time (r.upToFirstOccurrenceOf ("/", false, false));
        e.releaseWide = time (r.fromFirstOccurrenceOf ("/", false, false));
    }
    return e;
}
inline Sentence envelopeSentence (const Envelope& e)
{
    if (e.measured == 0) return { say (u8"測定できた点がないので、答えは出せません。", "Nothing was measured, so there is no answer."), true };
    if (e.attack.known || e.release.known)
    {
        const auto missing = say (u8"は 1 つの値に決まりませんでした", " did not settle on one value");
        const auto part = [&] (const juce::String& name, const Time& t) { return name + (t.known ? " " + t.text() : missing); };
        return { part (say (u8"アタック", "Attack"), e.attack) + say (u8"、", ", ")
                     + part (say (u8"リリース", "release"), e.release) + say (u8"。", "."), false };
    }
    if (e.same())
        return { say (u8"戻った音の音量は、測定した時間のすべてで送った音と同じです。",
                      "The returned level matches the sent level at every time measured."), false };
    return { say (u8"アタックとリリースは、1 つの値に決まりませんでした。", "Attack and release did not settle on one value."), true };
}

// ---- STEP: the waveform of one jump ----
struct Step
{
    Time settle;
    std::optional<double> over; // percent
    std::size_t measured {}, planned {};
};
// 測れなかった点がある時は、答えの文の後ろにその数を言う（全部測れた答えと読ませない）。
inline juce::String lostPoints (std::size_t measured, std::size_t planned)
{
    if (measured >= planned) return {};
    const auto lost = juce::String (int (planned - measured));
    return say (u8"（", " (") + lost
        + (planned - measured == 1 ? say (u8" 点は測定できていません）", " point not measured)")
                                   : say (u8" 点は測定できていません）", " points not measured)"));
}
inline Step step (const ResultSeries& s)
{
    // "L  MED3  OVER 65.342%  SETTLE 3.479ms"
    Step out;
    for (const auto& b : s.bins)
    {
        ++out.planned;
        if (b.coherent && finite (b.post)) ++out.measured;
    }
    out.settle = time (s.band.fromFirstOccurrenceOf ("SETTLE ", false, false));
    const auto over = s.band.fromFirstOccurrenceOf ("OVER ", false, false).upToFirstOccurrenceOf ("%", false, false);
    if (over.isNotEmpty() && over.containsOnly ("0123456789.")) out.over = over.getDoubleValue();
    return out;
}
inline Sentence stepSentence (const Step& s, double sampleRate)
{
    if (underOneSample (s.settle, sampleRate))
        return { say (u8"音は切り替わったその時から落ち着いています。", "The sound is settled from the moment the level changes."), false };
    if (! s.settle.known)
        return { say (u8"落ち着くまでの時間は、測定した中では決まりませんでした。", "The settling time was not found within this measurement.")
                     + lostPoints (s.measured, s.planned), true };
    return { japanese() ? say (u8"音が切り替わってから ", "") + thenJapanese (s.settle) + say (u8"で落ち着きます。", "")
                        : "Settles " + s.settle.text() + " after the level changes.", false };
}

// ---- IMPULSE: aligned in time, so it never claims a delay ----
struct Impulse
{
    std::optional<double> peakMs, peakDb;
    Time tail;            // to -60 dB
    juce::String preRing; // "0.50%" or nothing
    std::size_t measured {}, planned {};
};
inline Impulse impulse (const ResultSeries& s)
{
    Impulse out;
    double loud = 0.;
    for (const auto& b : s.bins)
    {
        ++out.planned;
        if (! (b.coherent && finite (b.post))) continue;
        ++out.measured;
        if (std::abs (*b.post) > loud) { loud = std::abs (*b.post); out.peakMs = b.x; }
    }
    if (out.peakMs) out.peakDb = 20. * std::log10 (loud);
    const auto tail = s.band.fromFirstOccurrenceOf (juce::String::fromUTF8 (u8"TO −60 dB "), false, false);
    out.tail = time (tail);
    const auto pre = s.band.fromFirstOccurrenceOf ("PRE-RING ", false, false).upToFirstOccurrenceOf ("   TO", false, false).trim();
    if (pre.endsWithChar ('%')) out.preRing = pre;
    return out;
}
inline Sentence impulseSentence (const Impulse& i, double sampleRate)
{
    if (! i.peakMs) return { say (u8"測定できた点がないので、答えは出せません。", "Nothing was measured, so there is no answer."), true };
    if (underOneSample (i.tail, sampleRate)) return { say (u8"響きは残りません。", "Nothing rings on."), false };
    if (i.tail.known)
        return { japanese() ? say (u8"一瞬の音の響きは、", "") + thenJapanese (i.tail) + say (u8"で 60 dB 小さくなります。", "")
                            : "A single click dies away by 60 dB " + juce::String (i.tail.bound ? "" : "in ") + i.tail.text() + ".", false };
    return { (japanese() ? say (u8"最大点は ", "") + milliseconds (*i.peakMs) + say (u8"（遅延補正後の時刻）です。", "")
                         : "The loudest point is at " + milliseconds (*i.peakMs) + " (delay aligned).")
                 + lostPoints (i.measured, i.planned), false };
}
}
