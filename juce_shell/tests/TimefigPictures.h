#pragma once

#include "CompactReviewShowcase.h"
#include <chrono>
#include <fstream>
#include <iostream>

// 2026-12-25 の図の直し（TIME の履歴・RUN・SHARP・SOUND・SIGNAL の計画）の絵と描く時間。
// 材料は作った値（実機の画面で読める大きさに合わせた並び）。測定の計算は通らない。
namespace hypha::tests
{
namespace timefig
{
constexpr std::uint64_t step = 4'800, end = 1'440'000;

// 実曲から測った 100 ms ごとの値（make_values.py）。
struct Sample { double m, s, tp, psr, corr, preM, preS, preTp, prePsr; };
inline const std::vector<Sample>& values()
{
    static const std::vector<Sample> loaded = []
    {
        std::vector<Sample> out;
        if (const auto* path = std::getenv ("KIRIN_TIMEFIG_VALUES"))
        {
            std::ifstream in (path);
            Sample v;
            while (in >> v.m >> v.s >> v.tp >> v.psr >> v.corr >> v.preM >> v.preS >> v.preTp >> v.prePsr) out.push_back (v);
        }
        return out;
    }();
    return loaded;
}
inline Sample sample (int i) { return values()[(size_t) i]; }

// cut: 4 秒だけ停止した所がある並び。
inline std::vector<KirinTimeHistoryEntryV2> lane (std::uint8_t target, bool cut)
{
    std::vector<KirinTimeHistoryEntryV2> out;
    bool previous = false;
    std::uint64_t segment = 1;
    for (int i = 0; i < 300; ++i)
    {
        if (cut && i >= 130 && i < 170) { previous = false; continue; }
        const auto v = sample (i);
        KirinTimeHistoryEntryV2 e {};
        e.epoch = 41; e.generation = 7; e.run = cut && i >= 170 ? 6 : 5;
        e.first_observed = e.last_observed = end - (std::uint64_t) (299 - i) * step;
        e.first_endpoint = e.last_endpoint = (std::int64_t) e.last_observed;
        e.total_count = 1; e.clock = 1;
        e.connects_previous = previous;
        if (! previous) ++segment;
        e.segment = segment;
        const bool delta = target == KIRIN_TIME_DELTA;
        const double row[] { delta ? v.m - v.preM : v.m, delta ? v.s - v.preS : v.s, delta ? v.tp - v.preTp : v.tp,
                             v.corr, delta ? v.psr - v.prePsr : v.psr };
        for (unsigned m = 0; m < 5u; ++m) { e.ranges[m] = { row[m], row[m], row[m] }; e.valid_count[m] = 1; }
        out.push_back (e);
        previous = true;
    }
    return out;
}

inline void time (observatory::View& view, bool stopped, std::uint8_t target, bool cut)
{
    KirinTimeSnapshotV2 p {};
    p.version = KIRIN_TIME_SNAPSHOT_VERSION; p.struct_size = sizeof (p); p.revision = 7;
    p.local_cutoff = end; p.post_span = { 41, 42, 7, 43, 48'000, 2, {} }; p.binding_revision = 11;
    p.signal_state = stopped ? KIRIN_SIGNAL_STATE_INACTIVE : KIRIN_SIGNAL_STATE_ACTIVE;
    p.selection_intent = 1;
    const auto last = sample (299);
    for (auto* component : { &p.main, &p.psr })
    {
        component->current.span = p.post_span; component->current.cutoff = end; component->current.run = 5;
        component->current.endpoint = 900'000; component->current.completion_age_ms = 300.0;
        component->current.remaining_ms = 100.0;
        component->current.state = stopped ? KIRIN_TIME_CURRENT_STOPPED : KIRIN_TIME_CURRENT_LIVE;
        component->current.clock = 1; component->current.finite_mask = 63;
        const double row[] { last.m, last.s, last.tp, last.psr, 14.1, last.corr };
        std::copy (std::begin (row), std::end (row), component->current.values);
    }
    p.main.current.target = target;
    p.psr.current.target = KIRIN_TIME_DELTA; p.psr.current.values[3] = last.psr - last.prePsr;
    if (target == KIRIN_TIME_DELTA)
    {
        p.main.current.values[0] = last.m - last.preM; p.main.current.values[1] = last.s - last.preS;
        p.main.current.values[2] = last.tp - last.preTp;
        p.main.current.values[3] = last.psr - last.prePsr;
    }
    p.psr.binding_revision = p.binding_revision; p.psr.pre_span = { 81, 82, 8, 83, 48'000, 2, {} };
    p.psr.pre_run = 9; p.psr.locator_identity = 12; p.psr.owner_identity = 13; p.psr.claim_identity = 14;
    if (stopped)
    {
        p.main.current.finite_mask = 1u << 1; p.psr.current.finite_mask = 0;
        p.main.history_hold = p.psr.history_hold = 1u;
    }
    const auto main = lane (target, cut), psr = lane (KIRIN_TIME_DELTA, cut);
    p.main.history_count = (decltype (p.main.history_count)) main.size();
    p.psr.history_count = (decltype (p.psr.history_count)) psr.size();
    if (! view.setTimeSnapshot (p, main, psr, 1'000, 1'000, true))
        std::cerr << "timefig: TIME snapshot refused\n";
}

inline KirinPerceptualBatch sharpness (double offset, double swing)
{
    auto batch = compact_review::sharpness();
    for (std::uint32_t i = 0; i < batch.count; ++i)
    {
        auto& v = batch.frames[i];
        v.pre_sharpness = 2.00 + 0.03 * std::sin (i * 0.31);
        v.delta_sharpness = offset + swing * std::sin (i * 0.17);
        v.post_sharpness = v.pre_sharpness + v.delta_sharpness;
    }
    batch.latest = batch.frames[batch.count - 1u];
    return batch;
}

inline KirinMeasureSoundView song()
{
    KirinMeasureSoundView v {};
    for (int i = 0; i < 60; ++i)
    {
        const auto x = sample (240 + i);
        v.points[v.count++] = { 5.9 - 0.1 * i, x.preM, x.m, x.m - x.preM };
    }
    return v;
}

inline measure_face::SignalSnapshot plan (measure_face::Wave wave, const char* family, double from, double to)
{
    measure_face::SignalSnapshot s;
    s.selection.plan = 91; s.selection.sampleRate = 48000;
    s.selection.buffer = 256; s.selection.repeats = 1; s.selection.host = "UI fixture";
    s.selection.format = "AU"; s.selection.family = family; s.selection.locked = false;
    s.selection.segments.push_back ({ wave, from, to, -18.0, 48'000, 0, "L/R" });
    s.plans.push_back (s.selection);
    return s;
}
}

inline bool writeTimefigPictures (const juce::File& directory)
{
    using namespace compact_review;
    using measure_face::Wave;
    if (! directory.createDirectory() || timefig::values().size() != 300) return false;
    material_cache::Lifetime editorMaterial;
    bool written = true;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        const juce::String lang (language == i18n::Language::japanese ? "ja" : "en");
        for (const auto& size : { std::array<int, 2> { 900, 600 }, std::array<int, 2> { 600, 400 },
                                  std::array<int, 2> { 450, 300 }, std::array<int, 2> { 300, 200 } })
        {
            const int width = size[0], height = size[1]; // a structured binding cannot be captured in C++17
            const std::unique_ptr<observatory::View> heap (new observatory::View (observatory::Role::post));
            auto& shell = *heap;
            shell.setVisible (true);
            shell.setSize (width, height);
            auto observation = frame();
            observation.meter.measurement_epoch = 41; // TIME の 1 回分と同じ測定
            shell.setObservatoryFrame (observation, true);
            shell.setWatchDisplay (watch(), true);
            shell.setHistory (history());
            shell.setConnection ("PRE 1976dd94", COL_LED_BLUE, observatory::ConnectionState::paired);
            const auto write = [&] (const char* name, const juce::Image& image) {
                written = written && freq_showcase::writePng (directory.getChildFile (
                    juce::String (name) + "-" + lang + "-" + juce::String (width) + ".png"), image);
            };
            const auto timed = [&] (const char* name, auto&& paint) {
                paint();
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 40; ++i) paint();
                const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count() / 40.0;
                std::cout << "TIMING " << name << " " << lang << " " << width << " " << ms << " ms" << std::endl;
            };
            shell.setDomain (observatory::Domain::time);
            for (const auto& [name, stopped, target, cut] : {
                     std::tuple<const char*, bool, std::uint8_t, bool> { "time", false, KIRIN_TIME_POST, false },
                     { "time-cut", false, KIRIN_TIME_POST, true },
                     { "time-stopped", true, KIRIN_TIME_POST, true },
                     { "time-delta", false, KIRIN_TIME_DELTA, false } })
            {
                timefig::time (shell, stopped, target, cut);
                shell.setAnalysisPage (analysis_navigation::Page::meters);
                const auto picture = [&] {
                    auto image = renderShell (shell);
                    TimePageNavigation navigation;
                    navigation.setPresentationContext (presentation::forEditor (width, height));
                    navigation.setDirect (width >= 450);
                    navigation.setPage (analysis_navigation::Page::meters);
                    paintInto (image, navigation, shell.timeNavigationBounds());
                    return image;
                };
                write (name, picture());
                timed (name, [&] { renderShell (shell); });
            }
            // RUN: 停止をはさんだ 2 回分の行。
            timefig::time (shell, false, KIRIN_TIME_POST, true);
            shell.setRunSummaryMode (true);
            shell.adoptRunHistory (1, timefig::lane (KIRIN_TIME_POST, true));
            write ("run", renderShell (shell));
            timed ("run", [&] { renderShell (shell); });
            shell.setRunSummaryMode (false);
            for (const auto& [name, offset, swing] : { std::tuple<const char*, double, double> { "sharp", 0.01, 0.006 },
                                                       { "sharp-wide", 0.32, 0.22 } })
            {
                PerceptualComponent sharp;
                sharp.setSignalActive (true);
                sharp.setBatch (timefig::sharpness (offset, swing));
                sharp.presentationTickAt (60'000.0);
                write (name, compose (shell, sharp, analysis_navigation::Page::perceptual));
                timed (name, [&] { compose (shell, sharp, analysis_navigation::Page::perceptual); });
            }
            shell.setDomain (observatory::Domain::measure);
            measure_face::AutoSnapshot prepared; prepared.run = 81; shell.setAutoSnapshot (prepared);
            shell.restoreMeasureMode (1);
            const auto v = timefig::song();
            // 保存できる結果がある時の見え方（絵の試験の決まりの token）。
            shell.setMeasureFilePresentation (73);
            shell.setMeasureSound (v, {}, "PRE / POST LUFS-M");
            write ("sound", renderShell (shell));
            timed ("sound", [&] { renderShell (shell); });
            shell.setMeasureFilePresentation (72);
            shell.restoreMeasureMode (2);
            shell.addToDesktop (juce::ComponentPeer::windowIsTemporary); // 開始の釦は見えていないと押せる状態にならない
            // 計画を選ぶ前の面（何も測っていない）。
            shell.setSignalSnapshot ({});
            write ("signal-none", renderShell (shell));
            for (const auto& [name, wave, family, from, to] : {
                     std::tuple<const char*, Wave, const char*, double, double> { "signal-sine", Wave::sine, "LEVEL x FREQ", 1000.0, 1000.0 },
                     { "signal-sweep", Wave::sweep, "RESPONSE", 20.0, 20000.0 },
                     { "signal-burst", Wave::burst, "TIME", 1000.0, 1000.0 } })
            {
                // 試験の台では支度の確認が来ないので、押せる状態（PRESS 1）を渡して実際の画面を撮る。
                auto ready = timefig::plan (wave, family, from, to);
                ready.status = juce::String::fromUTF8 (u8"PRESS 1 · −18 dBFS");
                ready.selection.origin = { 81, 1 };
                ready.plans = { ready.selection };
                shell.onSignalRequest = [] (bool, auto, auto) {};
                shell.onMeasureRequest = [] (const auto&) { return false; };
                shell.setMeasurePath (true, false, true);
                shell.syncProductPanel (true);
                shell.readProductSnapshots = [] (auto&, auto&) { return false; };
                shell.setSignalControls (71, true);
                shell.setAutoSnapshot (prepared);
                shell.setSignalSnapshot (ready);
                for (int i = 0; i < 13; ++i) { juce::Thread::sleep (100); shell.setSignalControls (71, true); }
                write (name, renderShell (shell));
                timed (name, [&] { renderShell (shell); });
            }
        }
    }
    return written;
}
}
