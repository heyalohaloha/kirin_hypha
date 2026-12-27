#pragma once
// A QUICK list as REAPER 7.71 on macOS returned it with the transport stopped
// (2026-12-24, one EQ bell and one 4:1 compressor), and the figure drawn from it.
#include "../src/measure/AutoResponseHero.h"
#include "SignalAnswerCases.h"
#include "AutoCardWordsCases.h"
#include "SoundHeroCases.h"
#include "SignalAnswerHeroCases.h"
#include "SignalHeroWordsCases.h"
namespace hypha::tests::response_hero_cases
{
using namespace measure_face;
inline constexpr std::array<double, 31> sweepHz {{ 20.141602, 24.902344, 31.494141, 39.916992, 50.170898, 62.988281, 79.833984, 99.975586, 124.87793, 160.03418,
        199.951172, 250.12207, 314.941406, 399.902344, 499.87793, 629.882812, 800.170898, 1000.12207, 1249.87793, 1599.975586,
        1999.87793, 2500.12207, 3150.146484, 4000.12207, 4999.87793, 6299.926758, 7999.87793, 10000.12207, 12499.87793,
        16000.12207, 19999.87793 }};
inline constexpr std::array<double, 31> bellDb {{ 0.002624, 0.004009, 0.006416, 0.010312, 0.016301, 0.025721, 0.041392, 0.065086, 0.101966, 0.168677, 0.266018,
        0.422789, 0.686554, 1.147421, 1.872925, 3.105547, 4.911019, 5.950833, 4.907915, 3.045612, 1.860864, 1.132164,
        0.681216, 0.404722, 0.248305, 0.14797, 0.084345, 0.047551, 0.024498, 0.009292, 0.002 }};
inline constexpr std::array<double, 31> compressorDb {{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }};
inline constexpr std::array<double, 9> bellTones {{ 0.066436, 0.066436, 0.066436, 5.942518, 5.942518, 5.942518, 0.081174, 0.081174, 0.081174 }};       // 101, 1016, 8127 Hz, each at -24, -12, 0 dBFS
inline constexpr std::array<double, 9> compressorTones {{ 0, -4.412121, -13.402642, 0, -4.412453, -13.399376, 0, -4.41245, -13.398867 }};

inline AutoSnapshot quickList (const std::array<double, 31>& response, const std::array<double, 9>& tones)
{
    AutoSnapshot out;
    out.run = out.autoObservedRun = 41; out.revision = 7;
    out.stage = SessionStage::complete;
    out.measured = out.decided = 34;
    out.status = "COMPLETE  HW UNCALIBRATED";
    const auto point = [] (std::uint64_t ordinal, std::uint32_t recipe, const char* family, Wave wave, double hz, double level, std::uint64_t frames) {
        ObservedPoint p;
        auto& s = p.selection;
        s.origin = { 41, ordinal }; s.plan = 2; s.sampleRate = 48000; s.buffer = 512; s.repeats = 3;
        s.host = "REAPER"; s.format = "VST3"; s.family = family; s.recipeCode = recipe; s.measuredChannels = 2;
        s.segments = {{ wave, hz, wave == Wave::sweep ? 20000. : hz, level, frames, 5, "L" }};
        p.measured = p.coherent = true; p.trial = 200 + ordinal;
        return p;
    };
    auto sweep = point (3, 23, "RESPONSE", Wave::sweep, 20., -18., 131072);
    auto pink = point (4, 13, "NOISE", Wave::pink, 0., -18., 4 * 48000);
    sweep.delta = 0.; pink.delta = 0.99;
    sweep.spectrum.resize (32); pink.spectrum.resize (32);
    for (std::size_t i = 0; i < 31; ++i)
    {
        const auto known = std::isfinite (response[i]);
        sweep.spectrum[i] = { known ? 3. : 1., sweepHz[i], 0., 0., 0., 0., 0., known ? response[i] : 0., 0., 0., 0. };
        pink.spectrum[i] = { 49., sweepHz[i], 0.999, 0., 0., 0., 0., 0., 0., known ? response[i] : 0., 0. };
    }
    out.points = { sweep, pink };
    std::uint64_t ordinal = 5;
    for (std::size_t i = 0; i < 9; ++i)
    {
        auto tone = point (ordinal++, 11, "LEVEL x FREQ", Wave::sine, std::array { 101., 1016., 8127. }[i / 3], double (i % 3) * 12. - 24., 48000);
        tone.delta = tone.low = tone.high = tones[i];
        out.points.push_back (tone);
    }
    out.rows = { { "DELAY", "0.00 samples", {}, sweep.selection.origin, {} },
                 { "AMPLITUDE", display_number::fixedAscii (tones[8], 2) + " dB", {}, out.points.back().selection.origin, {} },
                 { "DYNAMICS", {}, {}, {}, {} }, { "DISTORTION", {}, {}, {}, {} },
                 { "STEREO", {}, {}, {}, {} }, { "LOUDNESS", {}, {}, {}, {} } };
    // Left and right by a sweep each, with the same answer.
    for (const std::uint32_t recipe : { 32u, 33u })
    {
        auto side = point (ordinal++, recipe, "STEREO", Wave::sweep, 20., -18., 131072);
        side.selection.segments[0].channel = recipe == 32u ? "L" : "R";
        side.spectrum.resize (32);
        for (std::size_t i = 0; i < 31; ++i)
            side.spectrum[i] = { std::isfinite (response[i]) ? 3. : 1., sweepHz[i], std::isfinite (response[i]) ? response[i] : 0., 0., 0., 0., 0., 0., 0., 0., 0. };
        out.points.push_back (side);
    }
    return out;
}
// The same list as measured at 44.1 kHz: the noise and the tones last as long, so in fewer samples.
inline void atCdRate (AutoSnapshot& list)
{
    for (auto& p : list.points)
    {
        p.selection.sampleRate = 44100;
        for (auto& step : p.selection.segments)
            if (step.wave != Wave::sweep) step.frames = step.frames / 48000 * 44100;
    }
}
#include "AutoResponseHeroAddedCases.h"
inline void verify()
{
    using ::require;
    using namespace response_hero;
    added_points::verify();
    signal_hero_words_cases::verify();
    const auto bell = figure (quickList (bellDb, bellTones));
    KIRIN_REQUIRE (bell.runs.size() == 1 && bell.runs.front().size() == 31 && bell.measured == 31 && bell.tones.size() == 9);
    KIRIN_REQUIRE (bell.largest() != nullptr && std::abs (bell.largest()->hz - 1000.) < 20. && std::abs (bell.largest()->db - 5.95) < 0.02);
    KIRIN_REQUIRE (sameAtEveryLevel (bell) && bell.top >= 6. && bell.bottom <= -2.);
    const auto pressed = figure (quickList (compressorDb, compressorTones));
    const auto effect = largestLevelEffect (pressed);
    KIRIN_REQUIRE (! sameAtEveryLevel (pressed) && effect.quiet && effect.loud && effect.quiet->level == -24. && effect.loud->level == 0. && effect.change < -12.);
    KIRIN_REQUIRE (pressed.bottom <= -13.5 && pressed.top >= 3.);
    // A frequency that was not measured breaks the line; it is never bridged.
    auto holed = bellDb; holed[12] = std::numeric_limits<double>::quiet_NaN();
    const auto broken = figure (quickList (holed, bellTones));
    KIRIN_REQUIRE (broken.runs.size() == 2 && broken.measured == 30 && broken.planned == 31);
    // The list reads the left; left and right are compared by a sweep each. The sentence speaks for both
    // only when those agree wherever either has a value.
    KIRIN_REQUIRE (! bell.leftOnly && ! pressed.leftOnly && ! broken.leftOnly);
    const auto right = [] (AutoSnapshot& a) -> ObservedPoint& { return *std::find_if (a.points.begin(), a.points.end(), [] (const auto& p) { return p.selection.recipeCode == 33; }); };
    auto sided = quickList (bellDb, bellTones); right (sided).spectrum[4][2] += 0.049;
    KIRIN_REQUIRE (! figure (sided).leftOnly);
    right (sided).spectrum[4][2] += 0.002;
    KIRIN_REQUIRE (figure (sided).leftOnly && figure (sided).runs.size() == 1);
    sided = quickList (bellDb, bellTones); right (sided).spectrum[4][0] = 1.;
    KIRIN_REQUIRE (figure (sided).leftOnly);
    sided = quickList (bellDb, bellTones); right (sided).varying = true;
    KIRIN_REQUIRE (figure (sided).leftOnly);
    sided = quickList (bellDb, bellTones); sided.points.pop_back();
    KIRIN_REQUIRE (figure (sided).leftOnly);
    for (auto& p : sided.points) p.selection.measuredChannels = 1; // a mono list has no other side
    KIRIN_REQUIRE (! figure (sided).leftOnly);
    // A tone still moving is not drawn as one value and forbids "the same at every level".
    auto moving = quickList (bellDb, bellTones);
    moving.points[4].varying = true; moving.points[4].low = 0.; moving.points[4].high = 0.4;
    const auto unsettled = figure (moving);
    KIRIN_REQUIRE (unsettled.tones.size() == 9 && ! unsettled.tones[2].settled && unsettled.tones[2].high == 0.4 && ! sameAtEveryLevel (unsettled));
    // A missing tone must not claim sameness even if two levels remain.
    auto missing = bell; missing.tones.pop_back();
    KIRIN_REQUIRE (! sameAtEveryLevel (missing));
    KIRIN_REQUIRE (! completeToneGrid (missing) && levelDirection (missing) == 0);
    KIRIN_REQUIRE (levelDirection (pressed) == -1);
    auto reversal = pressed; reversal.tones[2].db = 1.0;
    KIRIN_REQUIRE (levelDirection (reversal) == 0);
    KIRIN_REQUIRE (levelDirection (unsettled) == 0);
    std::array<double, 31> flatResponse {}; std::array<double, 9> flatTones {};
    auto zero = figure (quickList (flatResponse, flatTones));
    KIRIN_REQUIRE (zeroAtEveryTone (zero));
    // At 44.1 kHz the sweep never reaches 20 kHz: the rest still answers. At 48 kHz the same hole is a point that failed.
    for (const auto shift : { 0., -6. })
    {
        auto top = flatResponse; auto tones = flatTones;
        top.fill (shift); tones.fill (shift); top[30] = std::numeric_limits<double>::quiet_NaN();
        auto cd = quickList (top, tones); const auto failed = figure (cd);
        atCdRate (cd);
        const auto whole = figure (cd);
        KIRIN_REQUIRE (failed.measured == 30 && failed.planned == 31 && whole.measured == 30 && whole.planned == 30 && ! whole.leftOnly);
        top[29] = top[30]; auto low = quickList (top, tones);
        atCdRate (low);
        KIRIN_REQUIRE (figure (low).planned == 30 && figure (low).measured == 29);
    }
    // At other rates "20 Hz" and "20 kHz" are read just outside those numbers, and still are two of the 31.
    {
        auto edge = quickList (flatResponse, flatTones);
        for (auto* p : { &edge.points[0], &edge.points[1] }) // the sweep and the noise are read at the same lines
        { p->spectrum[0][1] = 19.775391; p->spectrum[30][1] = 20001.21; }
        KIRIN_REQUIRE (figure (edge).planned == 31 && figure (edge).measured == 31);
    }
    for (auto& t : zero.tones) t.db = 0.05;
    KIRIN_REQUIRE (! zeroAtEveryTone (zero));
    // The card names the largest tone, and only once the list is over.
    auto named = quickList (bellDb, bellTones);
    nameLargestTone (named);
    KIRIN_REQUIRE (named.rows[1].reading == "5.94 dB" && std::abs (named.lookup (named.rows[1].origin)->selection.segments[0].hz - 1016.) < 1.);
    auto early = quickList (bellDb, bellTones); early.stage = SessionStage::measuring;
    nameLargestTone (early);
    KIRIN_REQUIRE (early.rows[1].reading == "0.08 dB");
    // A long list keeps its terrain.
    auto full = quickList (bellDb, bellTones); full.decided = 238;
    KIRIN_REQUIRE (! applies (full) && figure (full).empty());
    // The curve goes through each reading and stays between neighbours.
    std::vector<Dot> dots;
    for (std::size_t i = 0; i < 31; ++i) dots.push_back ({ float (i * 10), float (bellDb[i]) });
    const auto curve = smooth (dots);
    juce::PathFlatteningIterator walk (curve, {}, 0.01f);
    while (walk.next())
    {
        const auto i = std::size_t (juce::jlimit (0, 29, int (walk.x2 / 10.f)));
        KIRIN_REQUIRE (walk.y2 <= std::max (dots[i].y, dots[i + 1].y) + 0.002f && walk.y2 >= std::min (dots[i].y, dots[i + 1].y) - 0.002f);
    }
    // A press meets what is drawn there.
    const auto layout = MeasureLayout (Box { 20, 190, 860, 400 });
    const auto at = plane (layout, pressed);
    const auto& loud = *effect.loud;
    KIRIN_REQUIRE (hit (at, pressed, at.at (loud.hz, loud.db)) == loud.origin && ! hit (at, pressed, at.at (300., 2.5)));
    // A value annotation near 1 kHz must not touch the measured curve or dots.
    const auto bellPlane = plane (layout, bell);
    const auto peakPoint = bellPlane.at (bell.largest()->hz, bell.largest()->db);
    auto occupied = annotationObstacles (bellPlane, bell, {});
    occupied.push_back (juce::Rectangle<float> (26.f, 26.f).withCentre (peakPoint));
    const auto caption = safeAnnotation (bellPlane.plot, { peakPoint.x - 85.f, peakPoint.y - 43.f }, 170, 28, occupied);
    KIRIN_REQUIRE (caption && bellPlane.plot.contains (caption->toFloat()));
    KIRIN_REQUIRE (std::none_of (occupied.begin(), occupied.end(), [&] (const auto& ink) { return caption->toFloat().intersects (ink); }));
    KIRIN_REQUIRE (! safeAnnotation (bellPlane.plot, peakPoint, 170, 28, { bellPlane.plot }));
}
// The six cards as the same two runs filled them.
inline AutoSnapshot withCards (AutoSnapshot a, bool compressed)
{
    const auto origin = a.rows[0].origin;
    a.fileToken = 71;
    a.rows[0] = { "DELAY", compressed ? "0.00 samples" : "-1.17 ... 0.35 samples", juce::String::fromUTF8 (compressed ? u8"< \u2212144 dBFS" : u8"The delay differs by frequency. < \u2212144 dBFS"), origin, {} };
    a.rows[2] = { "DYNAMICS", compressed ? "STEP 65.34 % / 3.479 ms" : "STEP 44.19 % / 1.875 ms", {}, origin, {} };
    card_words_cases::addDistortionLimit (a, -132.45319809215172);
    signal_product::preferMeasuredToneCard (a);
    a.rows[4] = { "STEREO", "M/S 31/31", "PARTIAL", origin, {} };
    a.rows[5] = { "LOUDNESS", compressed ? juce::String::fromUTF8 (u8"\u22123.00 LU") : "1.37 LU", {}, origin, {} };
    if (! compressed) { card_words_cases::addProof (a, 0.066, -120.); signal_product::dynamics_answer::answerCard (a); }
    if (compressed) a.compressorEstimate = std::array<double, 2> { 3.9, -18. };
    return a;
}
#include "AutoCardFitCases.h"
template<class Save>
void render (observatory::View& view, Save&& save)
{
    view.setMeasureFilePresentation (71);
    std::array<double, 31> flat {}; std::array<double, 9> still {};
    auto partial = quickList (bellDb, bellTones);
    partial.stage = SessionStage::measuring; partial.measured = 9; partial.points.resize (6);
    view.setAutoSnapshot (partial); save ("20-quick-measuring");
    view.setAutoSnapshot (withCards (quickList (bellDb, bellTones), false)); save ("20-quick-bell");
    view.setAutoSnapshot (withCards (quickList (compressorDb, compressorTones), true)); save ("20-quick-compressor");
    view.setAutoSnapshot (quickList (flat, still)); save ("20-quick-flat");
    // A tilt that takes the top away, and one more list with a dip: the words go below it.
    auto dark = bellDb; auto darkTones = bellTones;
    for (std::size_t i = 0; i < 31; ++i) dark[i] = -10. * std::log10 (1. + std::pow (sweepHz[i] / 6000., 4.));
    for (std::size_t i = 0; i < 9; ++i) darkTones[i] = -10. * std::log10 (1. + std::pow (std::array { 101., 1016., 8127. }[i / 3] / 6000., 4.));
    view.setAutoSnapshot (quickList (dark, darkTones)); save ("20-quick-dark");
    for (auto& v : dark) v = 0.; for (std::size_t i = 0; i < 31; ++i) dark[i] = -bellDb[i];
    for (std::size_t i = 0; i < 9; ++i) darkTones[i] = -bellTones[i];
    view.setAutoSnapshot (quickList (dark, darkTones)); save ("20-quick-dip");
    std::array<double, 31> down {}; std::array<double, 9> downTones {}; down.fill (-6.); downTones.fill (-6.);
    view.setAutoSnapshot (quickList (down, downTones)); save ("20-quick-down6");
    view.setAutoSnapshot (withLeaks (0)); save ("20-quick-leak-none");
    view.setAutoSnapshot (withLeaks (2)); save ("20-quick-leak-all");
    verifyCardFit (view);
}
// One command for the contract and, given a folder, the four pictures alone.
inline int run (const juce::File& folder)
{
    using ::require;
    verify();
    signal_answer_cases::verify();
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        card_words_cases::verify (quickList (bellDb, bellTones));
        sound_hero_cases::verify();
    }
    auto preview = std::make_unique<observatory::View> (observatory::Role::post);
    preview->addToDesktop (juce::ComponentPeer::windowIsTemporary); // Start is offered only to a window on screen
    preview->setVisible (true);
    preview->setDomain (observatory::Domain::measure);
    preview->setSize (900, 600);
    preview->setSignalSnapshot ({});
    preview->restoreMeasureMode (0);
    preview->onSignalRequest = [] (bool, auto, auto) {};
    preview->onMeasureRequest = [] (const auto&) { return false; };
    preview->onMeasureSaveFile = [] (auto) {};
    preview->restoreAutoPlan (0);
    preview->syncProductPanel (true);
    preview->readProductSnapshots = [] (auto&, auto&) { return false; };
    preview->setMeasurePath (true, false, true);
    preview->setSignalControls (71, true);
    KIRIN_REQUIRE (folder.createDirectory().wasOk());
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        preview->setMeasurePath (true, false, true); // the header follows the language, as the editor timer does
        const auto save = [&] (const juce::String& name) {
            for (int i = 0; i < 6; ++i) // an offer has to have stood for a second before it can be pressed
            {
                if (i > 0) juce::Thread::sleep (220);
                preview->setMeasureFilePresentation (signal_answer_cases::pictureToken());
                preview->setSignalControls (71, true);
            }
            preview->setSize (899, 600); preview->setSize (900, 600);
            const auto pixels = preview->createComponentSnapshot (preview->getLocalBounds(), true, 2.f);
            juce::FileOutputStream stream (folder.getChildFile (name + (language == i18n::Language::english ? "-en-2x.png" : "-jp-2x.png")));
            KIRIN_REQUIRE (stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk()
                && juce::PNGImageFormat().writeImageToStream (pixels, stream));
        };
        render (*preview, save);
        signal_answer_cases::render (*preview, save);
        sound_hero_cases::render (*preview, save);
    }
    // Drawn last: a shown result stays in the view and would change the pictures above.
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        signal_hero_cases::render (*preview, folder, language == i18n::Language::english ? "en" : "jp", sweepHz, bellDb);
    }
    // The response figure without and with the added frequencies, at three sizes.
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        preview->setSignalSnapshot ({});
        preview->restoreMeasureMode (0);
        preview->setMeasurePath (true, false, true);
        for (const int width : { 900, 600, 300 })
            for (const bool with : { false, true })
            {
                preview->setSize (width, width * 2 / 3);
                preview->setAutoSnapshot (added_points::list (with));
                const auto pixels = preview->createComponentSnapshot (preview->getLocalBounds(), true, 2.f);
                juce::FileOutputStream stream (folder.getChildFile (juce::String ("added-") + (with ? "after-" : "before-")
                    + juce::String (width) + (language == i18n::Language::english ? "-en.png" : "-jp.png")));
                KIRIN_REQUIRE (stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk()
                    && juce::PNGImageFormat().writeImageToStream (pixels, stream));
            }
    }
    return 0;
}
}
