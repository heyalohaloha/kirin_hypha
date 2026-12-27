#pragma once

// 入力が一瞬切れた後（くり返しの折り返し、戻して再生、bypass の切り替え）、同じ開始点からの
// 新しい計測は、切れる前の終点より手前の位置から始まる。その値を「止まる前の古い値」として
// 捨てると、位置が前の終点を超えるまで「解析準備中」が消えない。時計は合成で、待ちは無い。
#include "../src/HyphaAbsoluteComponent.h"
#include "../src/HyphaAbsoluteHandoff.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaPerceptualComponent.h"
#include "../src/HyphaSpectrumComponent.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaSpectrumDisplay.h"
#include "../src/HyphaSpectrumGeometry.h"
#include "../src/HyphaPsbPainter.h"

#include <cstdlib>
#include <iostream>

namespace hypha::tests
{
namespace replay_after_stop
{
inline void require (bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::cerr << "Replay after stop contract failed at line " << line << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}

#define KIRIN_REPLAY_REQUIRE(expression) \
    hypha::tests::replay_after_stop::require ((expression), #expression, __LINE__)

constexpr int64_t aperture = 4'800;
constexpr int64_t epoch = 5'764'800;          // くり返しの先頭の少し後（48 kHz で約 120.1 秒）
constexpr int64_t loopEnd = epoch + 98 * aperture;

inline KirinPerceptualBatch sharpRun (int64_t end)
{
    KirinPerceptualBatch batch {};
    auto& view = batch.frames[0];
    view.status = KIRIN_SPECTRUM_ACTIVE;
    view.has_data = 1u;
    view.channel_mode = KIRIN_SPECTRUM_CHANNEL_LR;
    view.channels = 2u;
    view.sample_rate = 48'000u;
    view.aperture_samples = (uint32_t) aperture;
    view.pre_sharpness = 1.5;
    view.post_sharpness = 1.5;
    view.presentation_end_samples = end;
    view.state_epoch_samples = epoch;
    batch.count = 1u;
    batch.latest = view;
    return batch;
}

inline KirinAbsoluteBatch liveRun (int64_t end)
{
    KirinAbsoluteBatch batch {};
    auto& view = batch.frames[0];
    view.status = KIRIN_SPECTRUM_ACTIVE;
    view.has_data = 1u;
    view.channels = 2u;
    view.sample_rate = 48'000u;
    view.aperture_samples = (uint32_t) aperture;
    view.lufs_m = -14.0;
    view.true_peak = -3.0;
    view.sharpness = 1.5;
    view.presentation_end_samples = end;
    view.state_epoch_samples = epoch;
    view.generation = 7;
    batch.count = 1u;
    batch.latest = view;
    return batch;
}

inline void verifySharp()
{
    PerceptualComponent sharp;
    sharp.setBatch (sharpRun (loopEnd));
    KIRIN_REPLAY_REQUIRE (sharp.displayedSharp() != nullptr);
    sharp.setSignalActive (false);
    sharp.setSignalActive (true);
    sharp.setBatch (sharpRun (loopEnd)); // 止まる前に見た値そのものは、今の値にしない
    KIRIN_REPLAY_REQUIRE (sharp.displayedSharp() == nullptr);
    sharp.setBatch (sharpRun (epoch + aperture)); // 同じ開始点の次の回の最初の値
    KIRIN_REPLAY_REQUIRE (sharp.displayedSharp() != nullptr);
    KIRIN_REPLAY_REQUIRE (sharp.displayedSharp()->presentation_end_samples == epoch + aperture);

    PerceptualComponent single;
    single.setSnapshot (sharpRun (loopEnd).latest);
    single.setSignalActive (false);
    single.setSignalActive (true);
    single.setSnapshot (sharpRun (loopEnd).latest);
    KIRIN_REPLAY_REQUIRE (single.displayedSharp() == nullptr);
    single.setSnapshot (sharpRun (epoch + aperture).latest);
    KIRIN_REPLAY_REQUIRE (single.displayedSharp() != nullptr);
}

inline void verifyLive()
{
    AbsoluteComponent live;
    live.setBatchAt (liveRun (loopEnd), 60'000.0);
    KIRIN_REPLAY_REQUIRE (live.displayedSharp() != nullptr);
    live.setSignalActive (false);
    live.setSignalActive (true);
    live.setBatchAt (liveRun (loopEnd), 60'100.0);
    KIRIN_REPLAY_REQUIRE (live.displayedSharp() == nullptr);
    live.setBatchAt (liveRun (epoch + aperture), 60'200.0);
    KIRIN_REPLAY_REQUIRE (live.displayedSharp() != nullptr);
    KIRIN_REPLAY_REQUIRE (live.displayedSharp()->presentation_end_samples == epoch + aperture);
}

inline void verifyPsb()
{
    spectrum_display::PsbMotion motion;
    KirinPsbView frame {};
    frame.sample_rate = 48'000u;
    frame.aperture_samples = (uint32_t) aperture;
    frame.channels = 2u;
    frame.state_epoch_samples = epoch;
    frame.presentation_end_samples = loopEnd;
    KIRIN_REPLAY_REQUIRE (motion.accept (frame, true, 1'000.0));
    motion.stop();
    KIRIN_REPLAY_REQUIRE (! motion.olderThanLatest (frame));
    KIRIN_REPLAY_REQUIRE (! motion.accept (frame, true, 1'100.0));
    frame.presentation_end_samples = epoch + aperture;
    KIRIN_REPLAY_REQUIRE (! motion.olderThanLatest (frame));
    KIRIN_REPLAY_REQUIRE (motion.accept (frame, true, 1'200.0));
}

inline KirinSpectrumView freqFrame (int64_t end)
{
    KirinSpectrumView view {};
    view.status = KIRIN_SPECTRUM_ACTIVE;
    view.has_data = view.post_has_data = 1u;
    view.channel_mode = KIRIN_SPECTRUM_CHANNEL_LR;
    view.channels = 2u;
    view.sample_rate = 48'000u;
    view.aperture_samples = 4'096u;
    view.fft_size = 8'192u;
    view.min_hz = 10.0f;
    view.max_hz = 22'000.0f;
    view.approximate_below_hz = 35.15625f;
    view.presentation_end_samples = end;
    for (size_t band = 0; band < KIRIN_SPECTRUM_BAND_COUNT; ++band)
        view.pre_dbfs[band] = view.post_dbfs[band] = -20.0f;
    return view;
}

// FREQ も同じ。作り手の印（continuity）が分からない時は、位置だけで古いと決めない。
inline void verifyFreq()
{
    for (const bool batched : { false, true })
    {
        SpectrumComponent freq;
        freq.setSize (576, 280);
        freq.setSignalActive (true); // 画面は鳴っている時だけ新しい値を受ける
        const auto receive = [&freq, batched] (int64_t end)
        {
            if (! batched) { freq.setSnapshot (freqFrame (end)); return; }
            auto batch = std::make_unique<KirinSpectrumBatch>();
            batch->frames[0] = batch->latest = freqFrame (end);
            batch->count = 1u;
            freq.setBatch (*batch, 0u, 0u);
        };
        receive (loopEnd);
        KIRIN_REPLAY_REQUIRE (freq.presentedEndpointForTest() == loopEnd);
        freq.setSignalActive (false);
        freq.setSignalActive (true);
        receive (epoch + aperture);
        KIRIN_REPLAY_REQUIRE (freq.presentedEndpointForTest() == epoch + aperture);
    }
}

// 待っても PRE の解析が来ない時は、「準備中」ではなく理由と次の 1 手を出す。
inline void verifyNoAnswer()
{
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        const auto message = i18n::tr (juce::String (juce::CharPointer_UTF8 (
            "CANNOT COMPARE \xE2\x80\x94 CHECK PRE IS ON, THEN PLAY AGAIN")));
        for (const auto size : { juce::Point<int> (284, 150), juce::Point<int> (576, 280) })
        {
            SpectrumComponent freq;
            PerceptualComponent sharp;
            auto view = freqFrame (epoch);
            view.status = KIRIN_SPECTRUM_UNAVAILABLE;
            view.has_data = 0u;
            auto quiet = sharpRun (epoch).latest;
            quiet.status = KIRIN_SPECTRUM_UNAVAILABLE;
            quiet.has_data = 0u;
            freq.setSignalActive (true);
            sharp.setSignalActive (true);
            freq.setSnapshot (view);
            sharp.setSnapshot (quiet);
            for (juce::Component* component : { static_cast<juce::Component*> (&freq),
                                                static_cast<juce::Component*> (&sharp) })
            {
                component->setSize (size.x, size.y);
                text_style::ShownTextLog ink;
                component->createComponentSnapshot (component->getLocalBounds());
                KIRIN_REPLAY_REQUIRE (ink.texts().joinIntoString ({}).removeCharacters (" \n")
                                          .contains (message.removeCharacters (" ")));
                KIRIN_REPLAY_REQUIRE (! ink.hasOverwideLine (message));
            }
        }
    }
}

inline void verifySharpRestartAtSameEnd()
{
    AbsoluteComponent sharp;
    auto old = liveRun (loopEnd);
    old.reserved = 15;
    sharp.setBatchAt (old, 0);
    sharp.setSignalActive (false);
    sharp.clearSnapshot();
    sharp.setSignalActive (true);
    sharp.setBatchAt (old, 1000);
    KIRIN_REPLAY_REQUIRE (sharp.displayedSharp() == nullptr);
    auto replay = old;
    replay.reserved = 16;
    replay.frames[0].sharpness = replay.latest.sharpness = 2.5;
    sharp.setBatchAt (replay, 1010);
    KIRIN_REPLAY_REQUIRE (sharp.displayedSharp() && sharp.displayedSharp()->sharpness == 2.5);
    sharp.setBatchAt (old, 1600);
    KIRIN_REPLAY_REQUIRE (sharp.displayedRun() == 16 && sharp.displayedSharp()->sharpness == 2.5);
}

inline void verifyContinuousLaps (int bpm)
{
    AbsoluteComponent live, sharp;
    sharp.setSharpnessOnly (true);
    spectrum_display::PsbMotion psb;
    KirinAbsoluteBatch old {};
    KirinPsbView band {};
    band.status = KIRIN_SPECTRUM_ACTIVE;
    band.has_data = 1;
    band.sample_rate = 48000;
    band.aperture_samples = aperture;
    band.channels = 2;
    band.state_epoch_samples = epoch;
    const auto boundary = [bpm] (int64_t n) { return n * 48000 * 240 / bpm; };
    for (uint32_t lap = 1; lap <= 8; ++lap)
    {
        const auto length = boundary (lap) - boundary (lap - 1);
        const auto last = epoch + length / aperture * aperture;
        const auto time = double (boundary (lap - 1)) / 48.0;
        auto first = liveRun (epoch + aperture);
        first.reserved = lap;
        first.frames[0].sharpness = static_cast<double> (lap);
        first.latest = first.frames[0];
        const auto previousBand = band;
        band.reserved = lap;
        band.presentation_end_samples = epoch + aperture;
        band.shares[(lap - 1) % 2] = 0;
        band.shares[lap % 2] = 1;
        if (lap % 2 == 0)
        {
            KirinAbsoluteBatch waiting {};
            waiting.latest.status = KIRIN_SPECTRUM_WARMING_UP;
            live.setBatchAt (waiting, time);
            sharp.setBatchAt (waiting, time);
            psb.accept ({}, false, time);
        }
        live.setBatchAt (first, time + 1);
        sharp.setBatchAt (first, time + 1);
        KIRIN_REPLAY_REQUIRE (live.newestEndpointForTest() == epoch + aperture);
        KIRIN_REPLAY_REQUIRE (sharp.displayedSharp() && sharp.displayedSharp()->sharpness == lap);
        KIRIN_REPLAY_REQUIRE (! psb.olderThanLatest (band) && psb.accept (band, true, time + 1));
        KIRIN_REPLAY_REQUIRE (psb.shown[lap % 2] == 1);
        if (lap > 1)
        {
            live.setBatchAt (old, time + 510);
            sharp.setBatchAt (old, time + 510);
            KIRIN_REPLAY_REQUIRE (live.newestEndpointForTest() == epoch + aperture);
            KIRIN_REPLAY_REQUIRE (sharp.displayedSharp() && sharp.displayedSharp()->sharpness == lap);
            KIRIN_REPLAY_REQUIRE (psb.olderThanLatest (previousBand));
        }
        old = liveRun (last);
        old.reserved = lap;
        live.setBatchAt (old, time + 1200);
        sharp.setBatchAt (old, time + 1200);
        const auto early = band;
        band.presentation_end_samples = last;
        KIRIN_REPLAY_REQUIRE (psb.accept (band, true, time + 1200));
        KIRIN_REPLAY_REQUIRE (psb.olderThanLatest (early));
        live.setBatchAt (first, time + 1800);
        sharp.setBatchAt (first, time + 1800);
        KIRIN_REPLAY_REQUIRE (live.newestEndpointForTest() == last);
        KIRIN_REPLAY_REQUIRE (sharp.displayedSharp() && sharp.displayedSharp()->presentation_end_samples == last);
    }
}

inline void verifyWarmingLaps (int bpm)
{
    AbsoluteComponent live, sharp;
    sharp.setSharpnessOnly (true);
    SpectrumComponent psb;
    psb.setAbsoluteObservation (true);
    psb.setSignalActive (true);
    psb.setSize (576, 280);
    const auto bounds = psb.getLocalBounds().toFloat();
    const auto point = spectrum_geometry::subviewBoundsFor (spectrum_geometry::plotBoundsFor (bounds),
                        spectrum_geometry::visualScaleFor (bounds)).getCentre();
    const auto mouse = [&] (juce::Point<float> at) {
        return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0, 0, 0, 0, 0,
                                  &psb, &psb, {}, at, {}, 0, false };
    };
    psb.mouseDown (mouse (point));
    KIRIN_REPLAY_REQUIRE (psb.isPsbObservation());
    auto value = liveRun (loopEnd);
    value.reserved = 10;
    KirinPsbView band {};
    band.has_data = 1;
    band.status = KIRIN_SPECTRUM_ACTIVE;
    band.channels = 2;
    band.sample_rate = 48000;
    band.aperture_samples = aperture;
    band.shares[0] = 1;
    const auto publish = [&] (double now) {
        live.setBatchAt (value, now);
        sharp.setBatchAt (value, now);
        band.reserved = value.reserved;
        band.state_epoch_samples = value.latest.state_epoch_samples;
        band.presentation_end_samples = value.latest.presentation_end_samples;
        psb.setPsbSnapshotAt (band, now);
    };
    publish (0);
    const auto current = [&] {
        return live.displayedSharp() && sharp.displayedSharp() && psb.absolutePsbAvailableForTest();
    };
    KIRIN_REPLAY_REQUIRE (current());
    const auto boundary = [bpm] (int lap) { return bpm ? lap * 48000 * 240 / bpm : lap * 6144; };
    const auto wait = [&] (uint32_t run, double ms) {
        KirinAbsoluteBatch empty {};
        empty.latest.status = KIRIN_SPECTRUM_WARMING_UP;
        empty.reserved = run;
        live.setBatchAt (empty, ms);
        sharp.setBatchAt (empty, ms);
        KirinPsbView warming {};
        warming.status = empty.latest.status;
        warming.reserved = run;
        psb.setPsbSnapshotAt (warming, ms);
    };
    bool keptDuringGrace = true;
    for (int lap = 0; lap < 8; ++lap)
    {
        const double now = 1000 + boundary (lap) / 48.0;
        const auto run = uint32_t (11 + lap);
        wait (run, now);
        if (bpm || lap < 6) keptDuringGrace &= current();
        if (! bpm) continue;
        const auto end = live.newestEndpointForTest();
        value = liveRun (end + aperture);
        value.reserved = run - 1;
        publish (now + 110); // Last run arriving after the cut.
        KIRIN_REPLAY_REQUIRE (live.newestEndpointForTest() == end && current());
        value = liveRun (epoch + aperture);
        value.reserved = run;
        publish (now + 180);
        KIRIN_REPLAY_REQUIRE (current() && sharp.displayedRun() == run);
        const auto length = boundary (lap + 1) - boundary (lap);
        value = liveRun (epoch + length / aperture * aperture);
        value.reserved = run;
        publish (now + 1850);
        KIRIN_REPLAY_REQUIRE (current() && live.newestEndpointForTest() == value.latest.presentation_end_samples);
    }
    if (bpm)
    {
        KIRIN_REPLAY_REQUIRE (keptDuringGrace);
        return;
    }
    if (live.displayedSharp() || sharp.displayedSharp())
        std::cerr << "After seven 6144-sample wraps: LIVE=" << (live.displayedSharp() != nullptr)
                  << " SHARP=" << (sharp.displayedSharp() != nullptr) << '\n';
    KIRIN_REPLAY_REQUIRE (! live.displayedSharp() && ! sharp.displayedSharp());
    KIRIN_REPLAY_REQUIRE (keptDuringGrace);
    KIRIN_REPLAY_REQUIRE (! psb.absolutePsbAvailableForTest() && psb.displayedPsbForTest (0) == 1);
    KIRIN_REPLAY_REQUIRE (live.newestEndpointForTest() == loopEnd && sharp.frameCountForTest() == 1);
    psb.mouseMove (mouse (psb_painter::dataBounds (bounds, presentation::defaultContext()).getCentre()));
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        for (auto* component : std::array<juce::Component*, 3> { &live, &sharp, &psb })
        {
            component->setSize (576, 280);
            text_style::ShownTextLog ink;
            component->createComponentSnapshot (component->getLocalBounds());
            const auto words = ink.texts().joinIntoString (" ");
            KIRIN_REPLAY_REQUIRE (words.contains (i18n::tr ("LAST MEASUREMENT HELD")));
            KIRIN_REPLAY_REQUIRE (words.contains ("---"));
        }
    }
    publish (2000);
    KIRIN_REPLAY_REQUIRE (! live.displayedSharp() && ! psb.absolutePsbAvailableForTest());
    value = liveRun (epoch + aperture);
    value.reserved = 18;
    publish (2010);
    KIRIN_REPLAY_REQUIRE (current() && sharp.displayedRun() == 18);
    wait (19, 2100);
    wait (20, 2799);
    KIRIN_REPLAY_REQUIRE (current());
    wait (20, 2801);
    KIRIN_REPLAY_REQUIRE (! live.displayedSharp() && ! sharp.displayedSharp() && ! psb.absolutePsbAvailableForTest());
    value.reserved = 20;
    publish (3000);
    KIRIN_REPLAY_REQUIRE (current());
    for (int lap = 0; lap < 9; ++lap)
        wait (0, 3100 + lap * 80);
    wait (0, 3799);
    KIRIN_REPLAY_REQUIRE (current());
    wait (0, 3800);
    KIRIN_REPLAY_REQUIRE (! live.displayedSharp() && ! sharp.displayedSharp() && ! psb.absolutePsbAvailableForTest());
    value.reserved = 21;
    publish (3900);
    KIRIN_REPLAY_REQUIRE (current());
    value.reserved = band.reserved = 22;
    const auto recovered = [&] (double now) {
        const KirinAbsoluteHandoff timing { now - 4000.0, 23 };
        absolute_run::present (live, value, timing, now);
        absolute_run::present (sharp, value, timing, now);
        absolute_run::present (psb, band, timing, now);
    };
    recovered (4050);
    KIRIN_REPLAY_REQUIRE (current() && sharp.displayedRun() == 22);
    const auto count = sharp.numericPresentationCountForTest();
    recovered (4600);
    KIRIN_REPLAY_REQUIRE (sharp.numericPresentationCountForTest() == count);
    wait (23, 4699);
    KIRIN_REPLAY_REQUIRE (current());
    live.presentationTickAt (4700);
    sharp.presentationTickAt (4700);
    KIRIN_REPLAY_REQUIRE (! live.displayedSharp() && ! sharp.displayedSharp());
    wait (23, 4700);
    KIRIN_REPLAY_REQUIRE (! psb.absolutePsbAvailableForTest());
}

inline void verify()
{
    for (int bpm : { 0, 120, 123 }) verifyWarmingLaps (bpm);
    verifySharpRestartAtSameEnd();
    verifyContinuousLaps (120);
    verifyContinuousLaps (123);
    verifyFreq();
    verifyNoAnswer();
    verifySharp();
    verifyLive();
    verifyPsb();
    std::cout << "Replay after stop: PASS (SHARP, LIVE, PSB)\n";
}
}
}
