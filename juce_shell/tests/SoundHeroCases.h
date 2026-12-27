#pragma once
// SOUND while a song plays through PRE and POST, and after it stops. The song is six
// seconds of momentary loudness; a point the pair did not share is left out.
#include "../src/HyphaObservatoryView.h"
#include "../src/measure/SoundHero.h"
#include "SignalAnswerCases.h"
namespace hypha::tests::sound_hero_cases
{
inline KirinMeasureSoundView song (double gain, double pressed, bool gap)
{
    KirinMeasureSoundView v {};
    for (int i = 0; i < 60; ++i)
    {
        if (gap && i > 24 && i < 30) continue;
        const double t = 5.9 - 0.1 * i;
        const double pre = -17. + 3.2 * std::sin (i * 0.31) + 1.6 * std::sin (i * 0.83 + 1.) - (i < 6 ? 5. - i * 0.8 : 0.);
        const double post = pre + gain - pressed * std::max (0., (pre + 18.) * 0.75);
        v.points[v.count++] = { t, pre, post, post - pre };
    }
    return v;
}
inline juce::String summary (const KirinMeasureSoundView& v)
{
    const auto& p = v.points[v.count - 1];
    return measure_face::sound_hero::pairSummary (p.pre_lufs_m, p.post_lufs_m, p.delta_lu); // the editor's own line
}
inline void verify()
{
    using ::require;
    using namespace measure_face::sound_hero;
    const auto plain = figure (song (4., 0., false));
    KIRIN_REQUIRE (plain.runs.size() == 1 && plain.runs.front().size() == 60 && plain.last && std::abs (plain.last->delta - 4.) < 1.e-9);
    KIRIN_REQUIRE (plain.limit == 6. && plain.high - plain.low >= 18.);
    for (const auto& r : plain.runs.front()) KIRIN_REQUIRE (r.pre > plain.low && r.post < plain.high);
    // Five missing observations stay missing: two lines, never one across the gap.
    const auto broken = figure (song (2., 1., true));
    KIRIN_REQUIRE (broken.runs.size() == 2 && broken.runs[0].size() == 25 && broken.runs[1].size() == 30);
    auto unread = song (4., 0., false); unread.points[59].delta_lu = std::numeric_limits<double>::quiet_NaN();
    KIRIN_REQUIRE (figure (unread).last->ago > 0.09 && figure (unread).runs.size() == 1);
    KIRIN_REQUIRE (! figure ({}).last && figure ({}).runs.empty());
    const auto japanese = i18n::current() == i18n::Language::japanese;
    KIRIN_REQUIRE (sentence (4.04, 0.0, false) == (japanese ? juce::String::fromUTF8 (u8"いま、音が 4.0 LU 大きくなって出ています。") : juce::String ("4.0 LU louder at POST now.")));
    KIRIN_REQUIRE (sentence (-2.25, 0.1, true).contains (japanese ? juce::String::fromUTF8 (u8"小さくなって出ていました") : juce::String ("quieter at POST when it stopped")));
    // A value 1.2 s old is never called "now", nor the moment of the stop.
    KIRIN_REQUIRE (sentence (4., 1.2, false) == (japanese ? juce::String::fromUTF8 (u8"1.2 秒前に両方を測定できた時、音が 4.0 LU 大きくなって出ていました。")
                                                          : juce::String ("4.0 LU louder at POST 1.2 s ago, when both were last read.")));
    KIRIN_REQUIRE (sentence (4., 1.2, true) == (japanese ? juce::String::fromUTF8 (u8"止まる 1.2 秒前、音が 4.0 LU 大きくなって出ていました。")
                                                         : juce::String ("4.0 LU louder at POST 1.2 s before it stopped.")));
    KIRIN_REQUIRE (same (0.04) && same (-0.04) && ! same (0.06) && sentence (0.04, 0.0, false).contains ("0.0 LU"));
}
template<class Save>
void render (observatory::View& view, Save&& save)
{
    view.setAutoSnapshot ({});
    signal_answer_cases::pictureToken() = 73;
    view.restoreMeasureMode (1);
    const auto show = [&] (const KirinMeasureSoundView& v, const char* name) { view.setMeasureSound (v, {}, summary (v)); save (name); };
    show (song (4., 0., false), "23-sound-louder");
    show (song (0., 0., false), "23-sound-same");
    show (song (2., 1., true), "23-sound-compressor-gap");
    KirinMeterSession meter {}; meter.measurement_epoch = 5; meter.generation = 9;
    const auto v = song (4., 0., false);
    view.rememberSoundResult (73, summary (v), "14:20:05", meter, v);
    KIRIN_REQUIRE (view.showFinishedSound (73, meter)); save ("23-sound-finished");
    // Nothing has been read yet, so there is nothing to save either.
    signal_answer_cases::pictureToken() = 0; view.rememberSoundResult (0, {}, {}, {}, {});
    view.setMeasureSound ({}, "Waiting for the same 400 ms through PRE and POST.", {}); save ("23-sound-before");
    signal_answer_cases::pictureToken() = 71;
    view.restoreMeasureMode (0);
}
}
