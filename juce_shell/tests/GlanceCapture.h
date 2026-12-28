#pragma once

// 2026-12-25: 見た目の前後の絵の材料を、製品の計算の部品（FFI の engine）に実曲を流して作る。
// 値は engine が返した型のまま 1 つの file に書き、前の版と後の版の絵が同じ値を読む。
// PRE と POST は別の engine。POST は試験の加工（低域 −2 dB・高域 +2.5 dB・+1 dB）を通した同じ曲。
#include "kirin_hypha_ffi.h"
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

namespace hypha::tests
{
struct GlanceState
{
    KirinObservatoryFrame frame {};
    KirinWatchDisplay watch {};
    bool watched = false;
    std::vector<KirinMeterHistoryEntry> history;
    std::vector<KirinSpectrumView> pre, post;
};
struct GlanceCaptured { GlanceState playing, stopped, silent, hot; };

template <typename T> void glanceWrite (std::ofstream& out, const std::vector<T>& values)
{
    const auto count = static_cast<std::uint32_t> (values.size());
    out.write (reinterpret_cast<const char*> (&count), sizeof (count));
    out.write (reinterpret_cast<const char*> (values.data()), (std::streamsize) (count * sizeof (T)));
}
template <typename T> void glanceRead (std::ifstream& in, std::vector<T>& values)
{
    std::uint32_t count = 0;
    in.read (reinterpret_cast<char*> (&count), sizeof (count));
    if (! in || count > 100'000u) return;
    values.resize (count);
    in.read (reinterpret_cast<char*> (values.data()), (std::streamsize) (count * sizeof (T)));
}
inline void glanceSave (std::ofstream& out, const GlanceState& s)
{
    out.write (reinterpret_cast<const char*> (&s.frame), sizeof (s.frame));
    out.write (reinterpret_cast<const char*> (&s.watch), sizeof (s.watch));
    out.write (reinterpret_cast<const char*> (&s.watched), sizeof (s.watched));
    glanceWrite (out, s.history); glanceWrite (out, s.pre); glanceWrite (out, s.post);
}
inline void glanceLoad (std::ifstream& in, GlanceState& s)
{
    in.read (reinterpret_cast<char*> (&s.frame), sizeof (s.frame));
    in.read (reinterpret_cast<char*> (&s.watch), sizeof (s.watch));
    in.read (reinterpret_cast<char*> (&s.watched), sizeof (s.watched));
    glanceRead (in, s.history); glanceRead (in, s.pre); glanceRead (in, s.post);
}

// 24 bit ステレオ 48 kHz の WAV だけを読む。
inline std::vector<float> glanceWave (const char* path, double fromSeconds, double seconds)
{
    std::ifstream in (path, std::ios::binary);
    std::array<char, 12> riff {};
    in.read (riff.data(), 12);
    std::vector<float> out;
    while (in)
    {
        std::array<char, 4> id {}; std::uint32_t size = 0;
        in.read (id.data(), 4); in.read (reinterpret_cast<char*> (&size), 4);
        if (! in) break;
        if (std::memcmp (id.data(), "data", 4) != 0) { in.seekg (size + (size & 1u), std::ios::cur); continue; }
        in.seekg ((std::streamoff) (fromSeconds * 48'000.0) * 6, std::ios::cur);
        std::vector<unsigned char> raw ((size_t) (seconds * 48'000.0) * 6);
        in.read (reinterpret_cast<char*> (raw.data()), (std::streamsize) raw.size());
        for (size_t i = 0; i + 2 < (size_t) in.gcount(); i += 3)
        {
            const auto v = (std::int32_t) ((std::uint32_t) raw[i] << 8 | (std::uint32_t) raw[i + 1] << 16
                                           | (std::uint32_t) raw[i + 2] << 24);
            out.push_back ((float) (v / 2147483648.0));
        }
        break;
    }
    return out;
}

struct GlanceBiquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static GlanceBiquad shelf (double hz, double db, bool high)
    {
        const double A = std::pow (10.0, db / 40.0), w = 6.283185307179586 * hz / 48'000.0;
        const double c = std::cos (w), k = 2.0 * std::sqrt (A) * std::sin (w) / std::sqrt (2.0), s = high ? 1.0 : -1.0;
        const double a0 = (A + 1) - s * (A - 1) * c + k;
        return { A * ((A + 1) + s * (A - 1) * c + k) / a0, -2 * s * A * ((A - 1) + s * (A + 1) * c) / a0,
                 A * ((A + 1) + s * (A - 1) * c - k) / a0, 2 * s * ((A - 1) - s * (A + 1) * c) / a0,
                 ((A + 1) - s * (A - 1) * c - k) / a0 };
    }
    float run (float x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y;
        return (float) y;
    }
};

struct GlanceEngine
{
    static constexpr std::chrono::milliseconds oneBlock { 10 }; // the audio time of the 480 frames of one push
    std::unique_ptr<KirinHypha, decltype (&kirin_hypha_destroy)> handle { nullptr, kirin_hypha_destroy };
    std::int64_t position = 0;
    GlanceState state;
    bool open()
    {
        const std::array<std::uint8_t, 2> roles { KIRIN_CHANNEL_ROLE_LEFT, KIRIN_CHANNEL_ROLE_RIGHT };
        handle.reset (kirin_hypha_create (48'000, roles.data(), 2));
        if (handle == nullptr) return false;
        // 周波数の解析は POST の役でだけ動く。保存先は $HOME（呼ぶ側が試験用の空の場所にする）。
        kirin_hypha_enable_post_writes (handle.get());
        return kirin_hypha_set_spectrum_visible (handle.get(), true);
    }
    void push (const float* interleaved) // 10 ms
    {
        auto* h = handle.get();
        kirin_hypha_set_signal_state (h, KIRIN_SIGNAL_STATE_ACTIVE);
        kirin_hypha_note_capture_window (h, true, position, 480, KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE,
                                         0, false, 0, false, 0, 0, false, 0, false);
        auto due = std::chrono::steady_clock::now();
        for (int attempt = 0; attempt < 10 && ! kirin_hypha_push_samples (h, interleaved, 480, 2); ++attempt)
            std::this_thread::sleep_until (due += oneBlock);
        position += 480;
    }
    void readSpectrum (std::vector<KirinSpectrumView>& into)
    {
        KirinSpectrumView view {};
        if (! kirin_hypha_poll_spectrum (handle.get(), &view) || view.post_has_data == 0) return;
        if (! into.empty() && into.back().presentation_end_samples == view.presentation_end_samples) return;
        into.push_back (view);
        if (into.size() > 240u) into.erase (into.begin());
    }
    bool read (bool playing)
    {
        auto* h = handle.get();
        bool framed = false;
        auto due = std::chrono::steady_clock::now();
        for (int attempt = 0; attempt < 10 && ! framed; ++attempt)
        {
            framed = kirin_hypha_poll_observatory_frame (h, &state.frame);
            if (! framed) std::this_thread::sleep_until (due += oneBlock);
        }
        state.watched = kirin_hypha_poll_watch_display (h, playing, &state.watch);
        state.history.resize (600);
        std::uint32_t count = 0;
        for (int attempt = 0; attempt < 20 && count == 0; ++attempt)
        {
            if (! kirin_hypha_poll_meter_history_decimated (h, KIRIN_METER_HISTORY_10_HZ, 600, state.history.data(), 600, &count))
                count = 0;
            if (count == 0) std::this_thread::sleep_until (due += oneBlock);
        }
        state.history.resize (count);
        return framed;
    }
};

inline bool captureGlance (const char* wave, const char* destination)
{
    constexpr double seconds = 75.0;
    const auto pre = glanceWave (wave, 50.0, seconds);
    if (pre.size() < (size_t) (seconds * 48'000.0) * 2u) { std::cerr << "glance: wave too short\n"; return false; }
    auto post = pre;
    std::array<std::array<GlanceBiquad, 2>, 2> eq;
    for (auto& channel : eq) channel = { GlanceBiquad::shelf (120.0, -2.0, false), GlanceBiquad::shelf (6'000.0, 2.5, true) };
    for (size_t i = 0; i < post.size(); ++i)
    {
        auto& channel = eq[i & 1u];
        post[i] = 1.122f * channel[1].run (channel[0].run (post[i]));
    }
    GlanceEngine source, result, silent, hot;
    if (! source.open() || ! result.open() || ! silent.open() || ! hot.open()) { std::cerr << "glance: engine refused\n"; return false; }
    const std::array<float, 960> zeros {};
    const auto started = std::chrono::steady_clock::now();
    const size_t blocks = pre.size() / 960u;
    for (size_t block = 0; block < blocks; ++block)
    {
        source.push (pre.data() + block * 960u);
        result.push (post.data() + block * 960u);
        // 大きすぎる音: 後ろの 30 秒だけ同じ曲を +26 dB にする（0 LUFS 超えと本物の CLIP の回数）。
        std::array<float, 960> loud;
        const float gain = block >= blocks - 3'000u ? 20.0f : 1.0f;
        for (size_t i = 0; i < loud.size(); ++i) loud[i] = gain * post[block * 960u + i];
        hot.push (loud.data());
        if (block < 800u) silent.push (zeros.data()); // 無音は 8 秒。
        if (block == 799u) { silent.read (true); silent.readSpectrum (silent.state.post); }
        std::this_thread::sleep_until (started + std::chrono::milliseconds (10 * (block + 1)));
        if (block % 3u == 2u)
        {
            source.readSpectrum (source.state.post);
            result.readSpectrum (result.state.post);
            if (block < 800u) silent.readSpectrum (silent.state.post);
        }
    }
    if (! result.read (true) || ! hot.read (true)) return false;
    GlanceCaptured captured;
    captured.playing = result.state;
    captured.playing.pre = source.state.post;
    captured.silent = silent.state;
    captured.hot = hot.state;
    captured.hot.post = result.state.post;
    captured.hot.pre = source.state.post;
    kirin_hypha_set_signal_state (result.handle.get(), KIRIN_SIGNAL_STATE_INACTIVE);
    std::this_thread::sleep_for (std::chrono::milliseconds (700));
    if (! result.read (false)) return false;
    captured.stopped = result.state;
    captured.stopped.pre = source.state.post;
    std::ofstream out (destination, std::ios::binary);
    glanceSave (out, captured.playing); glanceSave (out, captured.stopped); glanceSave (out, captured.silent); glanceSave (out, captured.hot);
    for (const auto* s : { &captured.playing, &captured.stopped, &captured.silent, &captured.hot })
        std::cout << "glance: state " << (int) s->frame.signal_state << " history " << s->history.size()
                  << " spectrum " << s->pre.size() << "/" << s->post.size() << " watched " << s->watched
                  << " M " << s->frame.meter.lufs_m << " I " << s->frame.meter.lufs_i
                  << " maxTP " << s->frame.meter.max_true_peak << " LRA " << s->frame.meter.lra
                  << " clip " << s->frame.meter.clip_events[0] << "/" << s->frame.meter.clip_events[1] << "\n";
    return out.good();
}
}
