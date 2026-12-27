#pragma once
// SOUND on a large face: what went in (PRE), what came out (POST) and the distance
// between them, from the shared 400 ms observations alone. A missing one stays a gap.
#include "../HyphaMeasurePainter.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>
namespace hypha::measure_face::sound_hero
{
struct Reading { double ago {}, pre {}, post {}, delta {}; };
struct Figure
{
    std::vector<std::vector<Reading>> runs; // oldest first; a new run after every gap
    double low = -30., high = -12., limit = 3.;
    std::optional<Reading> last;
};
inline Figure figure (const KirinMeasureSoundView& view)
{
    Figure out;
    if (view.count == 0 || view.count > KIRIN_MEASURE_SOUND_POINTS) return out;
    double low = 1.e9, high = -1.e9, widest = 0., before = 0.;
    bool joined = false;
    for (std::uint32_t i = 0; i < view.count; ++i)
    {
        const auto& p = view.points[i];
        const auto known = [] (double v) { return std::isfinite (v) && std::abs (v) <= 1000.; };
        if (! std::isfinite (p.seconds_before_cutoff) || p.seconds_before_cutoff < 0. || p.seconds_before_cutoff > 6.
            || ! known (p.pre_lufs_m) || ! known (p.post_lufs_m) || ! known (p.delta_lu)) { joined = false; continue; }
        const Reading r { p.seconds_before_cutoff, p.pre_lufs_m, p.post_lufs_m, p.delta_lu };
        if (! joined || ! (before > r.ago && before - r.ago <= 0.17)) out.runs.emplace_back();
        out.runs.back().push_back (r);
        out.last = r;
        joined = true; before = r.ago;
        low = std::min ({ low, r.pre, r.post }); high = std::max ({ high, r.pre, r.post });
        widest = std::max (widest, std::abs (r.delta));
    }
    if (! out.last) return out;
    out.low = std::floor ((low - 1.) / 6.) * 6.;
    out.high = std::ceil ((high + 1.) / 6.) * 6.;
    while (out.high - out.low < 18.) { if (out.high - high < low - out.low) out.high += 6.; else out.low -= 6.; }
    for (const auto limit : { 3., 6., 12., 24., 48., 96., 192., 384., 768., 1536. })
        if (widest <= limit * 0.9) { out.limit = limit; break; }
    return out;
}
inline juce::String amount (double value) { return display_number::fixed (std::abs (value), 1); }
// The one line above the narrow SOUND figure; the difference is signed as in the list.
inline juce::String pairSummary (double pre, double post, double delta)
{
    return "PRE " + display_number::fixed (pre, 1) + "   POST " + display_number::fixed (post, 1)
         + " LUFS-M    " + juce::String::fromUTF8 (u8"Δ ") + display_number::signedFixed (delta, 1) + " LU";
}
inline bool same (double delta) { return amount (delta).retainCharacters ("123456789").isEmpty(); }
// One observation arrives every 0.1 s. An older last one is not "now": it says its age.
inline bool recent (double ago) { return ago <= 0.25; }
inline juce::String age (double ago) { return display_number::fixed (ago, 1); }
// The newest shared 400 ms, in words. After the end it speaks of the moment it stopped.
inline juce::String sentence (double delta, double ago, bool finished)
{
    const bool ja = i18n::current() == i18n::Language::japanese, past = finished || ! recent (ago);
    const auto n = amount (delta) + " LU";
    const auto jp = [] (const char* text) { return juce::String::fromUTF8 (text); };
    if (! ja)
    {
        const auto when = ! recent (ago) ? " " + age (ago) + (finished ? juce::String (" s before it stopped.") : juce::String (" s ago, when both were last read."))
                                         : juce::String (finished ? " when it stopped." : " now.");
        return same (delta) ? "Same loudness" + when.trimCharactersAtEnd (".") + ": " + n + "." : n + (delta > 0. ? " louder" : " quieter") + " at POST" + when;
    }
    const auto when = ! recent (ago) ? (finished ? jp (u8"止まる ") + age (ago) + jp (u8" 秒前、") : age (ago) + jp (u8" 秒前に両方を測定できた時、"))
                                     : jp (finished ? u8"止まる直前、" : u8"いま、");
    if (same (delta)) return when + jp (u8"音量は同じ") + jp (past ? u8"でした（差 " : u8"です（差 ") + n + jp (u8"）。");
    return when + jp (u8"音が ") + n + jp (delta > 0. ? u8" 大きくなって" : u8" 小さくなって") + jp (past ? u8"出ていました。" : u8"出ています。");
}
// 大きい数字の横に添える短い言葉。古い値・止まる前の値は、いつの値かを言う。
inline juce::String headline (double delta, double ago, bool finished)
{
    juce::String when;
    if (! recent (ago)) when = age (ago) + i18n::tr (finished ? " s before stop: " : " s ago: ");
    else if (finished) when = i18n::tr ("At stop: ");
    if (same (delta)) return when + i18n::tr ("Same loudness");
    return when + i18n::tr (delta > 0. ? "POST louder" : "POST quieter");
}
}
