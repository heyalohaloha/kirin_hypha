// The true peak limiter may lower the App only by what the music needs: never a hole, never a
// sample muted on its own, and nothing at all where the sound stays under -1 dBTP.
// Before 12-23 one instant without room was multiplied into the slow gain: loud music
// fell to -50 dB. Before 12-24 one sample was held back to zero, and with it the other channel.
#include "../src/app_compare/AppCompareMatch.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

using namespace hypha::app_compare;
using Pcm = std::vector<float>; // interleaved stereo

static void check (bool ok, const char* what, double seen = 0, int where = 0)
{
    if (! ok) { std::fprintf (stderr, "FAIL %s (%g, case %d)\n", what, seen, where); std::exit (1); }
}

// Written again here, apart from the product, zero extended. "meter": 4x, 48-point Hann sinc.
// "fine": 8x, 48 taps per phase, Kaiser 9.
struct Peaks { double meter = 0, fine = 0; double top() const { return std::max (meter, fine); } };
static Peaks truePeak (const Pcm& pcm)
{
    const double pi = std::acos (-1.0);
    const auto bessel = [] (double x) {
        double term = 1, sum = 1;
        for (int k = 1; k < 40; ++k) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; }
        return sum;
    };
    static double four[48], eight[7][48];
    for (int j = 0; j < 48; ++j)
        four[j] = (0.5 - 0.5 * std::cos (2 * pi * j / 48)) * (j == 24 ? 1.0 : std::sin ((j - 24) * pi / 4) / ((j - 24) * pi / 4));
    for (int p = 1; p < 8; ++p)
        for (int t = 0; t < 48; ++t)
        {
            const double d = t - 23 - p / 8.0;
            eight[p - 1][t] = std::sin (pi * d) / (pi * d) * bessel (9.0 * std::sqrt (std::max (0.0, 1 - d * d / 576))) / bessel (9.0);
        }
    Peaks top;
    const int frames = static_cast<int> (pcm.size() / 2);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::vector<double> x (static_cast<size_t> (frames + 96), 0.0);
        for (int i = 0; i < frames; ++i) x[static_cast<size_t> (i + 48)] = pcm[static_cast<size_t> (2 * i + ch)];
        for (int i = 0; i + 48 <= frames + 96; ++i)
        {
            const double* at = x.data() + i;
            top.fine = std::max (top.fine, std::abs (at[23]));
            for (const auto& phase : eight)
            {
                double sum = 0;
                for (int t = 0; t < 48; ++t) sum += at[t] * phase[t];
                top.fine = std::max (top.fine, std::abs (sum));
            }
            for (int p = 0; p < 4; ++p)
            {
                double sum = 0;
                for (int lag = 0; lag < 12; ++lag) sum += at[35 - lag] * four[lag * 4 + p];
                top.meter = std::max (top.meter, std::abs (sum));
            }
        }
    }
    return top;
}

struct Reader { const float* at; float sample (int i) const noexcept { return at[i]; } };
constexpr double limit = 0.891251;           // -1 dBTP: the meter reading and the finer one alike
constexpr double inner = 0.8810;             // what the limiter holds inside (-1.10 dBTP)

// What the App plays, with the 5 ms delay taken out again and its end drained.
static Pcm play (const Pcm& pcm, unsigned rate, int block, float base)
{
    auto monitor = std::make_unique<AppMonitor<4096>>();
    monitor->configure (rate);
    const int frames = static_cast<int> (pcm.size() / 2);
    Pcm out;
    out.reserve (pcm.size() + AppLookaheadLimiter::maxDelay * 2);
    for (int done = 0; done < frames; done += block)
    {
        const int n = std::min (block, frames - done);
        const Reader reader { pcm.data() + 2 * done };
        monitor->inspect (reader, n, 2, base, 1.0e9, false, true);
        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 2; ++ch) out.push_back (monitor->output (ch, i));
    }
    Pcm tail (AppLookaheadLimiter::maxDelay * 2);
    const int length = monitor->drain (tail.data(), 2);
    check (length == monitor->delaySamples(), "the whole delay line is still there to fade", length);
    out.insert (out.end(), tail.begin(), tail.begin() + 2 * length);
    out.erase (out.begin(), out.begin() + 2 * length);
    return out;
}

static std::uint32_t seed = 2463534242u;
static double noise()
{
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return seed / 2147483648.0 - 1.0;
}

// Bright, clipped material: each burst reaches the ceiling somewhere between two samples.
static Pcm music (int frames, bool clipped)
{
    Pcm pcm (static_cast<size_t> (2 * frames));
    double low[2] {};
    for (int i = 0; i < frames; ++i)
        for (int ch = 0; ch < 2; ++ch)
        {
            const double white = noise();
            low[ch] += 0.12 * (white - low[ch]);
            const double burst = 0.35 + 0.65 * std::exp (-(i % 6000) / 1500.0);
            const double x = burst * (1.6 * low[ch] + 0.45 * white + 0.35 * std::sin (i * 0.0072));
            pcm[static_cast<size_t> (2 * i + ch)] = static_cast<float> (clipped ? std::max (-0.9, std::min (0.9, 1.4 * x)) : 0.6 * x);
        }
    return pcm;
}

// Several voices and a beat, as a mix would be; full scale at its loudest.
static Pcm voices (int frames, unsigned rate)
{
    const double pi = std::acos (-1.0);
    const double hz[] { 55, 220, 277.18, 329.63, 1318.5, 3520, 9000 }, level[] { 0.5, 0.35, 0.25, 0.2, 0.15, 0.1, 0.06 };
    Pcm pcm (static_cast<size_t> (2 * frames));
    for (int i = 0; i < frames; ++i)
    {
        const double beat = 0.4 + 0.6 * std::exp (-(i % (rate / 8)) / (rate * 0.03));
        double sum = 0.08 * noise();
        for (int v = 0; v < 7; ++v) sum += level[v] * std::sin (2 * pi * hz[v] * i / rate + v);
        const auto x = static_cast<float> (std::max (-1.0, std::min (1.0, sum * beat)));
        pcm[static_cast<size_t> (2 * i)] = x;
        pcm[static_cast<size_t> (2 * i + 1)] = -0.7f * x;
    }
    return pcm;
}

static Pcm shape (int kind, int frames, unsigned rate)
{
    const double pi = std::acos (-1.0);
    Pcm pcm (static_cast<size_t> (2 * frames), 0.f);
    for (int i = 0; i < frames; ++i)
    {
        auto& l = pcm[static_cast<size_t> (2 * i)];
        auto& r = pcm[static_cast<size_t> (2 * i + 1)];
        if (kind == 0) { l = static_cast<float> (std::sin (2 * pi * 997 * i / rate)); r = static_cast<float> (std::cos (2 * pi * 997 * i / rate)); }
        if (kind == 1) l = r = static_cast<float> (std::sin (2 * pi * 0.2497 * i + 0.7));
        if (kind == 2) l = r = (i % 48) < 24 ? 1.f : -1.f;
        if (kind == 3) { l = static_cast<float> (noise()); r = static_cast<float> (noise()); }
        if (kind == 4 && i == frames / 2) { l = 1.f; r = -1.f; }
    }
    return pcm;
}

// No sample of either channel may fall below 0.9 of the gain the loudest peak needs.
static int holes (const Pcm& in, const Pcm& out, float base, double needed)
{
    int count = 0;
    for (size_t i = 0; i < in.size(); ++i)
    {
        const auto x = in[i] * base;
        count += std::abs (x) > 1.0e-4f && ! (out[i] / x >= 0.9 * needed);
    }
    return count;
}

static int cases = 0;
static double loudest = 0, loudestFine = 0;

// Every block size plays the same bits; the peaks are read once.
static Pcm everyBlock (const Pcm& pcm, unsigned rate, float base, int id)
{
    const auto first = play (pcm, rate, 512, base);
    check (first.size() == pcm.size(), "as many frames out as in", static_cast<double> (first.size()), id);
    for (const int block : { 1, 7, 32, 64, 2048, 4096 })
    {
        const auto other = play (pcm, rate, block, base);
        check (std::memcmp (first.data(), other.data(), first.size() * sizeof (float)) == 0,
               "the block size does not change the sound", block, id);
        ++cases;
    }
    const auto peaks = truePeak (first);
    loudest = std::max (loudest, peaks.meter);
    loudestFine = std::max (loudestFine, peaks.fine);
    check (peaks.meter <= limit, "meter true peak stays at or below -1 dBTP", 20 * std::log10 (peaks.meter), id);
    check (peaks.fine <= limit, "finer true peak stays at or below -1 dBTP", 20 * std::log10 (peaks.fine), id);
    ++cases;
    return first;
}

// The audit's three samples: the only sound of the right channel must not vanish.
static void threeSamples()
{
    int id = 100;
    for (const unsigned rate : { 44100u, 48000u, 96000u })
        for (const float sign : { 1.f, -1.f })
            for (const int swap : { 0, 1 })
            {
                Pcm pcm (2 * 4096, 0.f);
                const float left[] { .89f, .89f, -.89f }, right[] { 0.f, 0.f, .5f };
                for (int i = 0; i < 3; ++i)
                {
                    pcm[static_cast<size_t> (2 * (509 + i) + swap)] = sign * left[i];
                    pcm[static_cast<size_t> (2 * (509 + i) + 1 - swap)] = sign * right[i];
                }
                const double needed = std::min (1.0, inner / truePeak (pcm).top());
                const auto out = everyBlock (pcm, rate, 1.f, ++id);
                check (holes (pcm, out, 1.f, needed) == 0, "three samples: neither channel is lost",
                       holes (pcm, out, 1.f, needed), id);
            }
}

// A lone peak is turned down and nothing else is: bit for bit until 5 ms before it, within
// 0.1 dB from 55 ms after it, and bit for bit again from 200 ms.
static void lonePeak()
{
    for (const unsigned rate : { 44100u, 48000u, 88200u, 96000u, 176400u, 192000u })
    {
        const int frames = static_cast<int> (rate), at = frames / 2;
        Pcm pcm (static_cast<size_t> (2 * frames));
        for (int i = 0; i < frames; ++i)
            pcm[static_cast<size_t> (2 * i)] = pcm[static_cast<size_t> (2 * i + 1)] = static_cast<float> (0.3 * std::sin (i * 0.031));
        for (int i = 0; i < 4; ++i) pcm[static_cast<size_t> (2 * (at + i))] = (i & 1) ? -1.6f : 1.6f;
        const auto out = play (pcm, rate, 512, 1.f);
        check (truePeak (out).meter <= limit, "lone peak held", truePeak (out).meter, static_cast<int> (rate));
        const int before = at - static_cast<int> (rate / 200), after = at + 4 + static_cast<int> (rate * 55 / 1000);
        const int settled = at + 4 + static_cast<int> (rate / 5); // 200 ms: fully back
        for (int i = 0; i < 2 * frames; ++i)
        {
            const int frame = i / 2;
            if (frame >= before && frame <= after) continue;
            const float x = pcm[static_cast<size_t> (i)], y = out[static_cast<size_t> (i)];
            if (frame < before || frame > settled)
                check (y == x, "away from the peak the sound is untouched", frame - at, static_cast<int> (rate));
            else
                check (std::abs (y) <= std::abs (x) && std::abs (y) >= std::abs (x) * 0.98855f,
                       "55 ms after the peak the gain is back within 0.1 dB", frame - at, static_cast<int> (rate));
        }
        ++cases;
    }
}

// Loud but under the ceiling for as long as it likes: not a bit changes.
static void justUnder()
{
    for (const unsigned rate : { 44100u, 48000u, 96000u })
    {
        Pcm pcm (static_cast<size_t> (rate) * 2);
        for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = static_cast<float> (0.879 * std::sin (static_cast<double> (i / 2) * 0.031));
        const auto out = play (pcm, rate, 512, 1.f);
        check (std::memcmp (out.data(), pcm.data(), pcm.size() * sizeof (float) - 2048 * sizeof (float)) == 0,
               "a sustained sound just under -1.1 dBTP is untouched", 0, static_cast<int> (rate));
        ++cases;
    }
}

// A loud stretch (80 ms, 5.8 dB more than the ceiling allows) is held by the slow layer, not by the
// limiter alone: it is back within 0.1 dB after (up to 6.0 dB / 96 dB/s) + two 10 ms ticks = 83 ms,
// not the 55 ms of a single peak.
static void loudStretch()
{
    for (const unsigned rate : { 44100u, 48000u, 96000u })
    {
        const size_t frames = rate * 2 / 5, from = rate * 14 / 100, to = rate * 22 / 100, back = to + rate * 9 / 100;
        Pcm pcm (frames * 2);
        for (size_t i = 0; i < frames; ++i)
            pcm[2 * i] = pcm[2 * i + 1] = static_cast<float> ((i >= from && i < to ? 1.6 : 0.1)
                                                               * std::sin (2 * std::acos (-1.0) * 440 * static_cast<double> (i) / rate));
        const auto out = play (pcm, rate, 512, 1.f);
        double worst = 0;
        for (size_t i = 2 * back; i < 2 * frames; ++i)
            if (std::abs (pcm[i]) > 0.01f) worst = std::max (worst, std::abs (20 * std::log10 (static_cast<double> (out[i]) / pcm[i])));
        check (worst <= 0.1, "a loud stretch is let go within 90 ms", worst, static_cast<int> (rate));
        ++cases;
    }
}

// The largest values the receiver still takes: full level again within a second.
static void afterHugeValue()
{
    for (const unsigned rate : { 44100u, 48000u, 96000u })
        for (const int length : { 1, static_cast<int> (rate / 10) })
        {
            const int frames = static_cast<int> (rate) * 3;
            Pcm pcm (static_cast<size_t> (2 * frames));
            for (int i = 0; i < frames; ++i)
                pcm[static_cast<size_t> (2 * i)] = pcm[static_cast<size_t> (2 * i + 1)]
                    = static_cast<float> (0.2 * std::sin (i * 0.031));
            for (int i = 0; i < length; ++i) pcm[static_cast<size_t> (2 * (1000 + i))] = (i & 8) ? -8.f : 8.f;
            auto monitor = std::make_unique<AppMonitor<4096>>();
            monitor->configure (rate);
            int back = -1;
            for (int done = 0; done + 64 <= frames; done += 64)
            {
                const Reader reader { pcm.data() + 2 * done };
                monitor->inspect (reader, 64, 2, 1.f, 1.0e9, false, true);
                for (int i = 0; i < 64; ++i)
                    if (monitor->gain (i) < 0.999999) back = done + i;
            }
            const double seconds = static_cast<double> (back - 1000 - length - monitor->delaySamples()) / rate;
            std::printf ("after 8.0 for %d frames at %u Hz: full level after %.3f s\n", length, rate, seconds);
            check (length > 1 || seconds <= 1.0, "one huge value does not linger", seconds, static_cast<int> (rate));
            ++cases;
        }
}

int main()
{
    int id = 0;
    for (const bool clipped : { true, false })
    {
        const auto pcm = music (24000, clipped);
        const double peak = truePeak (pcm).top();
        for (const unsigned rate : { 44100u, 48000u, 96000u })
            for (const double over : { -0.5, 0.0, 1.0, 3.0, 6.0 })
            {
                const auto base = static_cast<float> (inner / peak * std::pow (10.0, over / 20));
                const auto out = everyBlock (pcm, rate, base, ++id);
                const double needed = std::pow (10.0, -(std::max (0.0, over) + boostReserveDb (rate)) / 20);
                check (holes (pcm, out, base, needed) == 0, "no sample of either channel is lost",
                       holes (pcm, out, base, needed), id);
                if (over < 0)
                    for (size_t i = 0; i < pcm.size(); ++i)
                        check (out[i] == static_cast<float> (pcm[i] * static_cast<double> (base)),
                               "below the ceiling the App is untouched", static_cast<double> (i), id);
            }
    }
    id = 200;
    for (const unsigned rate : { 44100u, 48000u, 88200u, 96000u, 176400u, 192000u })
    {
        for (int kind = 0; kind < 5; ++kind)
        {
            const auto pcm = shape (kind, 6000, rate);
            const double needed = std::min (1.0, inner / truePeak (pcm).top()) * std::pow (10.0, -boostReserveDb (rate) / 20);
            const auto out = everyBlock (pcm, rate, 1.f, ++id);
            check (holes (pcm, out, 1.f, needed) == 0, "full scale shapes keep every sample",
                   holes (pcm, out, 1.f, needed), id);
        }
        const auto mix = voices (static_cast<int> (rate / 4), rate);
        const double needed = std::min (1.0, inner / truePeak (mix).top()) * std::pow (10.0, -boostReserveDb (rate) / 20);
        const auto out = everyBlock (mix, rate, 1.f, ++id);
        check (holes (mix, out, 1.f, needed) == 0, "a full mix keeps every sample", holes (mix, out, 1.f, needed), id);
    }
    threeSamples();
    lonePeak();
    justUnder();
    loudStretch();
    afterHugeValue();
    std::printf ("PASS %d peak guard cases, loudest meter %.4f dBTP, finer %.4f dBTP\n",
                 cases, 20 * std::log10 (loudest), 20 * std::log10 (loudestFine));
}
