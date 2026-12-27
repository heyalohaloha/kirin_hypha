#pragma once
// What a finished SIGNAL figure may say: only from measured points, a bound as a
// bound, and the 1 kHz card from the nearest point that was really measured.
#include "../src/measure/SignalTimeWords.h"
#include "../src/signal/ProductFloorText.h"
namespace hypha::tests::signal_hero_words_cases
{
using namespace measure_face;
namespace hero = measure_face::signal_hero;
inline ResultSeries response (std::initializer_list<std::pair<double, std::optional<double>>> points)
{
    ResultSeries s;
    for (const auto& [hz, db] : points)
    {
        SampleBin b;
        b.x = hz; b.post = db; b.coherent = db.has_value();
        if (! b.coherent) b.missingReason = "NO QUALIFIED RESPONSE";
        s.bins.push_back (b);
    }
    return s;
}
inline void verify()
{
    using ::require;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        const bool ja = language == i18n::Language::japanese;
        const auto u = [] (const char* text) { return juce::String::fromUTF8 (text); };
        // The 1 kHz card is the nearest measured point with its own frequency.
        const auto bell = hero::response (response ({ { 101., 0.07 }, { 1016., 5.94 }, { 8127., 0.08 } }));
        KIRIN_REQUIRE (bell.near1k && bell.near1k->hz == 1016. && bell.peak && bell.peak->hz == 1016.);
        KIRIN_REQUIRE (hero::responseSentence (bell, false).text.contains ("+5.94 dB"));
        KIRIN_REQUIRE (hero::responseSentence (bell, true).text.startsWith (ja ? u (u8"ピンクノイズで") : juce::String ("With pink noise")));
        // A point not measured ends the run, and no claim is made for every frequency.
        const auto holed = hero::response (response ({ { 101., 0. }, { 1016., {} }, { 8127., 0. } }));
        KIRIN_REQUIRE (holed.runs.size() == 2 && holed.measured == 2 && holed.planned == 3 && holed.near1k->hz != 1016.);
        KIRIN_REQUIRE (hero::responseSentence (holed, false).reason);
        KIRIN_REQUIRE (! hero::responseSentence (holed, false).text.contains (ja ? u (u8"すべて") : juce::String ("every")));
        const auto flat = hero::response (response ({ { 101., 6.02 }, { 1016., {} }, { 8127., 6.02 } }));
        KIRIN_REQUIRE (! flat.flat() && ! hero::responseSentence (flat, false).text.contains (ja ? u (u8"すべて") : juce::String ("every")));
        const auto still = hero::response (response ({ { 101., 0. }, { 1016., 0.01 } }));
        KIRIN_REQUIRE (hero::responseSentence (still, false).text.contains ("0.0 dB") && ! hero::responseSentence (still, false).reason);
        const auto nothing = hero::response (response ({ { 101., {} } }));
        KIRIN_REQUIRE (! nothing.peak && nothing.runs.empty() && hero::responseSentence (nothing, false).reason);

        // A lead about the range is written only when part of it is missing.
        KIRIN_REQUIRE (hero::responseSentence (bell, false).text.startsWith (ja ? u (u8"変化が最も大きいのは ") : juce::String ("Largest change: ")));
        const auto part = hero::response (response ({ { 101., 0.07 }, { 1016., 5.94 }, { 8127., {} } }));
        KIRIN_REQUIRE (hero::responseSentence (part, false).text.startsWith (ja ? u (u8"測定できた範囲で、") : juce::String ("Largest measured change: ")));
        // Orders without a value are named, runs of three or more as a range.
        hero::Harmonics orders;
        for (int n = 2; n <= 24; ++n)
        {
            orders.bars.push_back ({ n, n * 1000., {} });
            if (n != 3 && n < 15) orders.bars.back().dbc = -90.;
            if (orders.bars.back().dbc) ++orders.measured;
        }
        KIRIN_REQUIRE (hero::missingOrders (orders) == (ja ? u (u8"測定できなかった倍音：3・15〜24 次") : juce::String ("Harmonics not measured: 3, 15-24")));
        orders.measured = 0;
        KIRIN_REQUIRE (hero::missingOrders (orders).isEmpty()); // the figure already says that none was measured

        // A time below the resolution stays an upper bound.
        const auto bound = hero::time ("<0.1ms");
        KIRIN_REQUIRE (bound.known && bound.bound && bound.text().contains (ja ? u (u8"以内") : juce::String ("within")));
        KIRIN_REQUIRE (! hero::time (u (u8"—")).known);
        ResultSeries env;
        for (const auto db : { -33., -9. })
        {
            SampleBin b; b.x = double (env.bins.size()); b.pre = db; b.post = db - 8.9; b.coherent = true;
            env.bins.push_back (b);
        }
        env.band = "L MED3 63/10-90% A<0.1/3.7 R542/584ms";
        const auto timed = hero::envelope (env);
        KIRIN_REQUIRE (timed.attack.bound && timed.release.ms == 542. && timed.releaseWide.ms == 584.);
        const auto said = hero::envelopeSentence (timed).text;
        KIRIN_REQUIRE (said.contains (ja ? u (u8"アタック 0.1 ms 以内、リリース 542 ms。") : juce::String ("Attack within 0.1 ms, release 542 ms.")));
        env.band = "L";
        KIRIN_REQUIRE (hero::envelopeSentence (hero::envelope (env)).reason);
        ResultSeries stepped;
        stepped.band = "L  MED3  OVER 65.342%  SETTLE 3.479ms";
        KIRIN_REQUIRE (hero::stepSentence (hero::step (stepped), 48000.).text.contains ("3.48 ms") && *hero::step (stepped).over > 65.);
        stepped.band = u (u8"L  MED3  OVER 65.342%  SETTLE —");
        KIRIN_REQUIRE (hero::stepSentence (hero::step (stepped), 48000.).reason);
        // A time below one sample is never written as a number.
        stepped.band = "L  MED3  OVER 0.000%  SETTLE <0.001ms";
        KIRIN_REQUIRE (hero::underOneSample (hero::step (stepped).settle, 48000.));
        KIRIN_REQUIRE (! hero::stepSentence (hero::step (stepped), 48000.).text.contains ("0.001"));
        KIRIN_REQUIRE (! hero::underOneSample (hero::time ("<0.1ms"), 48000.) && hero::isNear1k (1016.) && ! hero::isNear1k (800.2));
        {
            // A sweep opens on its response, whatever order the worker answered in.
            std::array<double, 31> hz {}, bell {};
            for (std::size_t i = 0; i < 31; ++i) hz[i] = 20. * std::pow (1000., double (i) / 30.);
            auto snap = signal_hero_cases::snapshot (signal_hero_cases::Kind::sweep, signal_hero_cases::Material::real, hz, bell);
            KIRIN_REQUIRE (snap.results.size() == 2 && snap.results.front().metric == Metric::phaseRad);
            KIRIN_REQUIRE (snap.responsePages() == 2 && snap.results[snap.resultIndex()].metric == Metric::responseDb);
            snap.response.page = 1;
            KIRIN_REQUIRE (snap.results[snap.resultIndex()].metric == Metric::phaseRad);
        }

        // Harmonics: the limit is a bound, and below it there is no pillar.
        ResultSeries harmonics;
        for (const auto db : { -96., -80.2 })
        {
            SampleBin b; b.x = 1000. * double (harmonics.bins.size() + 2); b.post = db; b.coherent = true;
            harmonics.bins.push_back (b);
        }
        const auto loud = hero::harmonics (harmonics, 1000., "THD -80.22 dB 20 Hz - 20.0 kHz");
        KIRIN_REQUIRE (loud.largest && loud.largest->order == 3 && loud.measured == 2 && loud.total.value.contains ("80.22"));
        const auto low = hero::harmonics (harmonics, 1000., "THD " + signal_product::floorText (-132.4531981) + " 20 Hz - 20.0 kHz");
        KIRIN_REQUIRE (low.total.belowLimit && low.total.value.contains ("132.4") && low.measured == 0 && ! low.largest);
        KIRIN_REQUIRE (hero::harmonicSentence (low).text.contains (ja ? u (u8"未満") : juce::String ("below the limit")));
        KIRIN_REQUIRE (! hero::harmonics (harmonics, 1000., "COMPLETE").total.known());

        // An aligned impulse never claims a delay.
        ResultSeries click;
        for (const auto v : { 0.0, 0.92, 0.01 })
        {
            SampleBin b; b.x = double (click.bins.size()) - 1.; b.post = v; b.coherent = true;
            click.bins.push_back (b);
        }
        click.band = u (u8"L   PRE-RING <0.01%   TO −60 dB <0.001 ms");
        const auto pulse = hero::impulse (click);
        KIRIN_REQUIRE (pulse.peakMs && *pulse.peakMs == 0. && pulse.tail.bound && pulse.preRing == "<0.01%");
        KIRIN_REQUIRE (! hero::impulseSentence (pulse, 48000.).text.contains ("0.001"));
        click.band = u (u8"L   PRE-RING —   TO −60 dB —");
        KIRIN_REQUIRE (hero::impulseSentence (hero::impulse (click), 48000.).text.contains (ja ? u (u8"遅延補正後の時刻") : juce::String ("aligned")));
    }
}
}
