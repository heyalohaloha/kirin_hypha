#pragma once
// The short answers on the AUTO cards, and the evidence without which none is given.
#include "../src/measure/AutoCardWords.h"
#include "../src/signal/ProductToneGroup.h"
#include "../src/signal/ProductDelayText.h"
namespace hypha::tests::card_words_cases
{
using namespace measure_face;
// Eight static levels, the attack / release observation and one M / S pair, as the EQ run held them.
inline void addProof (AutoSnapshot& a, double gain, double leak)
{
    const auto like = a.points.front();
    std::uint64_t ordinal = 20;
    for (int i = 0; i < 8; ++i)
    {
        auto p = like; p.spectrum.clear();
        p.selection.origin = { a.run, ordinal++ }; p.selection.recipeCode = 12; p.selection.family = "STATIC";
        p.selection.segments = {{ Wave::sine, 1000., 0., -42. + 6. * i, 48000, 5, "L" }};
        p.trial = 300 + ordinal; p.delta = gain; p.measuredInput = -42. + 6. * i;
        a.points.push_back (p);
    }
    a.dynamicsGainUnchanged = { a.run, ordinal++ };
    for (std::uint32_t recipe : { 34u, 35u })
    {
        auto p = like;
        p.selection.origin = { a.run, ordinal++ }; p.selection.recipeCode = recipe; p.selection.family = "STEREO";
        p.selection.segments = {{ Wave::sweep, 20., 20000., -18., 131072, 5, recipe == 34u ? "M" : "S" }};
        p.trial = 300 + ordinal;
        for (std::size_t i = 0; i < 31; ++i) p.spectrum[i] = { i < 20 ? 15. : 3., p.spectrum[i][1], 1.5, 0., 0., 0., leak, 0., 0., 0., 0. };
        a.points.push_back (p);
    }
    a.rows[4] = { "STEREO", "M/S 31/31", "PARTIAL", a.points.back().selection.origin, {} };
}
// One THD tone whose harmonics stayed below what it could resolve, then two empty items.
inline void addDistortionLimit (AutoSnapshot& a, double bound)
{
    auto p = a.points.front(); p.spectrum.clear();
    p.selection.origin = { a.run, 60 }; p.selection.recipeCode = 27; p.selection.family = "HARMONICS"; p.selection.repeats = 3;
    p.selection.segments = {{ Wave::sine, 1000., 0., -18., 65536, 5, "L" }}; p.selection.focus = 0;
    p.trial = 360; p.delta = bound; p.low = p.high = 0.; p.varying = false; p.coherent = false; p.levelFocus = 3;
    a.points.push_back (p);
    a.rows[3] = { "DISTORTION", {}, "BELOW PRE OR VARYING", {}, {} };
}
inline void verifyDistortion (const AutoSnapshot& run)
{
    auto a = run; addDistortionLimit (a, -132.45319809215172);
    const auto before = a;
    signal_product::preferMeasuredToneCard (a);
    KIRIN_REQUIRE (a.rows[3].reading == "<= -132.4 dB" && a.rows[3].state == "THD -18 dBFS" && a.rows[3].presentsReading (false) && ! a.rows[3].origin.valid());
    const auto words = card_words::distortion (a.rows[3]);
    KIRIN_REQUIRE (words && words->value.contains ("-132.4 dB") && words->line.startsWith ("THD"));
    // A value or another reason on the card stands; a second tone at the same level gives no answer.
    auto b = before; b.rows[3].reading = "-60.00 dBc"; signal_product::preferMeasuredToneCard (b); KIRIN_REQUIRE (b.rows[3].reading == "-60.00 dBc");
    b = before; b.rows[3].state = "Noise keeps this from settling on one value."; signal_product::preferMeasuredToneCard (b); KIRIN_REQUIRE (b.rows[3].reading.isEmpty());
    b = before; b.points.push_back (b.points.back()); b.points.back().selection.origin.ordinal = 61; signal_product::preferMeasuredToneCard (b); KIRIN_REQUIRE (b.rows[3].reading.isEmpty());
    b = before; b.points.back().delta = 0.; signal_product::preferMeasuredToneCard (b); KIRIN_REQUIRE (b.rows[3].reading.isEmpty());
    // The tone is clean at 1 kHz and a low one is not: the largest measured distortion stays, never the last or the bound.
    b = before;
    const auto add = [&] (std::uint32_t recipe, std::uint64_t ordinal, double value) {
        auto q = b.points.front(); q.spectrum.clear(); q.varying = false; q.coherent = true; q.measured = true; q.levelFocus = 0;
        q.selection.origin = { b.run, ordinal }; q.selection.recipeCode = recipe; q.selection.repeats = 3; q.trial = 300 + ordinal; q.delta = q.low = q.high = value;
        if (recipe == 25) { q.spectrum.resize (2); q.spectrum[0] = { 15., 50.4, -61., value, -70., -80., 0., 0., 0., 0., 0. }; q.spectrum[1] = { 15., 1000., -120., -121., -122., -123., 0., 0., 0., 0., 0. }; }
        b.points.push_back (q); };
    add (25, 62, -40.); add (40, 63, -52.5); add (42, 64, -119.);
    b.rows[3] = { "DISTORTION", "MAX FOLD -119.00 dBc", {}, { b.run, 64 }, {} };
    signal_product::preferMeasuredToneCard (b);
    KIRIN_REQUIRE (b.rows[3].reading == "H3 -40.00 dBc @ 50.4 Hz" && b.rows[3].origin.ordinal == 62 && b.rows[3].presentsReading (b.lookup (b.rows[3].origin) != nullptr));
    b.points.erase (b.points.end() - 3); b.rows[3] = { "DISTORTION", {}, "BELOW PRE OR VARYING", {}, {} };
    signal_product::preferMeasuredToneCard (b); KIRIN_REQUIRE (b.rows[3].reading == "SMPTE -52.50 dBc" && b.rows[3].state.isEmpty());
    // A measured THD comes first.
    b = before; auto& p = b.points.back(); p.levelFocus = 1; p.coherent = true; p.delta = p.low = p.high = -80.38;
    signal_product::preferMeasuredToneCard (b); KIRIN_REQUIRE (b.rows[3].reading == "-80.38 dB" && b.rows[3].origin.valid());
    KIRIN_REQUIRE (! card_words::distortion (b.rows[3]));
}
inline void verify (const AutoSnapshot& run)
{
    verifyDistortion (run);
    using ::require;
    using namespace signal_product::dynamics_answer;
    auto base = run; addProof (base, 0.066, -120.);
    const auto same = sameAtEveryLevel (base);
    KIRIN_REQUIRE (same && same->spread == 0. && base.lookup (same->origin)->selection.recipeCode == 12);
    // One missing level, one level 0.06 dB off, a level still moving, or no attack / release proof: no answer.
    auto a = base; a.points.erase (a.points.end() - 3); KIRIN_REQUIRE (! sameAtEveryLevel (a));
    a = base; a.points[a.points.size() - 4].delta += 0.06; KIRIN_REQUIRE (! sameAtEveryLevel (a));
    a = base; a.points[a.points.size() - 4].varying = true; KIRIN_REQUIRE (! sameAtEveryLevel (a));
    a = base; a.points[a.points.size() - 4].selection.segments[0].peakDbfs = a.points[a.points.size() - 5].selection.segments[0].peakDbfs; KIRIN_REQUIRE (! sameAtEveryLevel (a));
    a = base; a.dynamicsGainUnchanged = {}; KIRIN_REQUIRE (! sameAtEveryLevel (a));
    // The exact time response moves to the details, never away.
    a = base; a.rows[2] = { "DYNAMICS", "STEP 44.19 % / 1.875 ms", {}, a.rows[0].origin, {} };
    answerCard (a);
    KIRIN_REQUIRE (a.rows.size() == 7 && a.rows[6].title == "STEP" && a.rows[6].reading == "STEP 44.19 % / 1.875 ms" && a.rows[2].reading == "0.00 dB");
    const auto japanese = i18n::current() == i18n::Language::japanese;
    const auto level = card_words::dynamics (a.rows[2]);
    KIRIN_REQUIRE (level && level->value == card_words::say (u8"音量で変わらない", "Same at all levels"));
    KIRIN_REQUIRE (! card_words::dynamics (a.rows[6]));
    const auto stereo = card_words::stereo (a, a.rows[4], a.lookup (a.rows[4].origin));
    KIRIN_REQUIRE (stereo && stereo->value.endsWith ("0.00 dB") && stereo->line == card_words::say (u8"漏れは一部だけ測定", "Leakage: partial"));
    auto holed = a; holed.points.back().spectrum[30][0] = 1.;
    KIRIN_REQUIRE (! card_words::stereo (holed, holed.rows[4], holed.lookup (holed.rows[4].origin)));
    auto uneven = a; uneven.points.back().spectrum[7][2] = 1.25;
    KIRIN_REQUIRE (card_words::stereo (uneven, uneven.rows[4], uneven.lookup (uneven.rows[4].origin))->value.endsWith ("0.25 dB"));
    // A delay card never shows the -144 dBFS floor of another reading.
    const auto bands = card_words::delay ({ "DELAY", "-1.17 ... 0.35 samples", {}, {}, {} }, "The delay differs by frequency.");
    KIRIN_REQUIRE (bands && bands->value == (japanese ? juce::String::fromUTF8 (u8"-1.17〜+0.35") : juce::String ("-1.17 to +0.35")) && bands->line.startsWith ("samples"));
    const auto late = card_words::delay ({ "DELAY", "2.05 ... 3.78 samples", {}, {}, {} }, "The delay differs by frequency.");
    KIRIN_REQUIRE (late && late->value == (japanese ? juce::String::fromUTF8 (u8"2.05〜3.78") : juce::String ("2.05 to 3.78")));
    const auto plain = card_words::delay ({ "DELAY", "0.00 samples", {}, {}, {} }, {});
    KIRIN_REQUIRE (plain && plain->value == "0.00 samples" && plain->line.isEmpty());
    // A fraction of a sample is said only where it was proven; otherwise "about" a whole one.
    namespace signal = hypha::signal_product;
    KIRIN_REQUIRE (signal::delayText (100.414, false) == "100.41 samples" && signal::delayText (64.3, false) == "64.30 samples");
    KIRIN_REQUIRE (signal::delayText (100.768, true) == (japanese ? juce::String::fromUTF8 (u8"約 101 samples") : juce::String ("about 101 samples")));
    KIRIN_REQUIRE (card_words::relative ({ "LOUDNESS", "1.37 LU", {}, {}, {} }) == "+1.37 LU" && card_words::relative ({ "LOUDNESS", "0.00 LU", {}, {}, {} }) == "0.00 LU");
    KIRIN_REQUIRE (card_words::relative ({ "LOUDNESS", "-3.00 LU", {}, {}, {} }) == "-3.00 LU" && card_words::relative ({ "AMPLITUDE", "5.94 dB", {}, {}, {} }) == "+5.94 dB");
    KIRIN_REQUIRE (card_words::relative ({ "AMPLITUDE", "5.94 dBFS", {}, {}, {} }) == "5.94 dBFS" && card_words::relative ({ "DISTORTION", "0.01 dB", {}, {}, {} }) == "0.01 dB");
}
}
