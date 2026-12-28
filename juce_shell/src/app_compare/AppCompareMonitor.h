#pragma once

#include "AppCompareMatch.h"
#include "AppCompareLimiter.h"
#include "AppCompareLimitReason.h"

namespace hypha::app_compare
{
// Render-thread monitor. Fixed state only: 3 s of K-weighted energies, a 5 ms delay line with its
// look-ahead limiter and one block of output. A is never changed here.
template<int maxFrames>
class AppMonitor final
{
    struct Filter
    {
        double shelf1 {}, shelf2 {}, rlb1 {}, rlb2 {};
    };
    static constexpr double ceiling = AppLookaheadLimiter::ceiling;
    static constexpr int sustainTicks = 5; // 50 ms: an excess longer than the fast release
    // A sustained excess brings the slow gain down to this, not to the ceiling itself (N1799).
    double settledCeiling = ceiling;
    AppPeakLoss<maxFrames> peakLoss;
    AppLookaheadLimiter limiter;
    std::array<Filter, 2> filters {};
    std::array<double, 300> energy {}; // 300 consecutive 10 ms sums, no loudness gate
    std::array<double, sustainTicks> needed {};
    std::array<float, maxFrames * 2> played {};
    std::array<double, maxFrames> applied {}, share {};
    double b0 {}, b1 {}, b2 {}, a1 {}, a2 {}, r1 {}, r2 {};
    double bucket = 0, attenuation = 1, desired = 1, sustained = 1, tickNeed = 1, up = 1, down = 1;
    // The slow gain is the lower of two layers: the +10 LU guard (back at 12 dB/s), and what a lasting
    // peak excess needs. The second comes back at 96 dB/s: 40-100 Hz sines 3 and 6 dB over the ceiling
    // distort below -140 dB with it (-26 to -70 dB without the layer) and it is gone in under 80 ms.
    double loud = 1, peakHold = 1, peakUp = 1;
    // The matched base in effect. While the App plays, a new match is reached in one glide, never in a step.
    // 0: the next block starts at its own base.
    double glide = 0, glideUp = 1, glideDown = 1;
    static constexpr double glideUpDbPerSecond = 6.0, glideDownDbPerSecond = 24.0;
    static constexpr double sustainReleaseDbPerSecond = 96.0;
    unsigned elapsed = 0, index = 0, filled = 0, tick = 0, needIndex = 0;
    double away = 0; // frames the DAW played since the App was last heard, not yet counted into the glide
    int emitted = 0;
    bool limited = false, primed = false;
    void clearSustain() noexcept
    {
        needed.fill (1.0);
        sustained = tickNeed = 1;
        needIndex = 0;
    }
public:
    // Same shelf and RLB as ReferenceTargetLoudnessWindow::KWeighting.
    // The isolated wire-only target cannot link the REF/FFI headers.
    void configure (unsigned rate) noexcept
    {
        primed = true;
        reset();
        peakLoss.configure (rate);
        if (! rate) return;
        const auto pi = std::acos (-1.0);
        const auto k = std::tan (pi * 1681.974450955533 / rate), q = 0.7071752369554196;
        const auto h = std::pow (10.0, 3.999843853973347 / 20.0), m = std::pow (h, 0.4996667741545416);
        const auto d = 1.0 + k / q + k * k;
        b0 = (h + m * k / q + k * k) / d;
        b1 = 2.0 * (k * k - h) / d;
        b2 = (h - m * k / q + k * k) / d;
        a1 = 2.0 * (k * k - 1.0) / d;
        a2 = (1.0 - k / q + k * k) / d;
        const auto r = std::tan (pi * 38.13547087602444 / rate), rq = 0.5003270373238773;
        const auto rd = 1.0 + r / rq + r * r;
        r1 = 2.0 * (r * r - 1.0) / rd;
        r2 = (1.0 - r / rq + r * r) / rd;
        const auto s = std::tan (pi * 38.13547087602444 / 48000.0), sd = 1.0 + s / rq + s * s;
        const auto scale = (1.0 - r1 + r2) / (1.0 - 2.0 * (s * s - 1.0) / sd + (1.0 - s / rq + s * s) / sd);
        b0 *= scale;
        b1 *= scale;
        b2 *= scale;
        tick = rate / 100;
        up = std::pow (10.0, MatchSlew::upPerSecond / (20.0 * rate));
        down = std::pow (10.0, -MatchSlew::downPerSecond / (20.0 * rate));
        peakUp = std::pow (10.0, sustainReleaseDbPerSecond / (20.0 * rate));
        glideUp = std::pow (10.0, glideUpDbPerSecond / (20.0 * rate));
        glideDown = std::pow (10.0, -glideDownDbPerSecond / (20.0 * rate));
        settledCeiling = ceiling * std::pow (10., -boostReserveDb (rate) / 20.);
        limiter.configure (rate);
    }

    void reset() noexcept
    {
        if (! primed) return;
        peakLoss.reset();
        filters = {};
        energy = {};
        limiter.clear();
        clearSustain();
        primed = false;
        attenuation = desired = loud = peakHold = 1;
        glide = away = 0;
        bucket = 0;
        elapsed = index = filled = 0;
    }

    // Back to the same App of the same comparison after "frames" of the DAW. What protects the ear stays: the gain in
    // effect goes on up from where it was, as if it had been gliding all the time, and the 3 s window has aged.
    void resume (std::uint64_t frames) noexcept
    {
        if (! primed) return;
        discontinuePcm();
        peakLoss.reset();
        away += static_cast<double> (frames);
        const auto silent = tick ? std::min<std::uint64_t> (frames / tick, energy.size()) : 0;
        for (std::uint64_t i = 0; i < silent; ++i)
        {
            energy[index] = 0;
            index = (index + 1) % energy.size();
        }
        filled = std::min<unsigned> (static_cast<unsigned> (energy.size()), filled + static_cast<unsigned> (silent));
    }

    // PCM continuity is shorter-lived than the selected MATCH. A missing
    // block resets only filter/delay memory, not measured energy or safe gain.
    void discontinuePcm() noexcept
    {
        filters = {};
        limiter.clear();
    }

    template<class Reader>
    bool inspect (const Reader& reader, int frames, int channels, float base,
                  double targetEnergy, bool capped, bool follow = true) noexcept
    {
        if (! primed) { limited = capped; primed = true; }
        if (! (glide > 0)) glide = base;
        else if (away > 0) glide = base > glide ? std::min<double> (base, glide * std::pow (glideUp, away))
                                                : base; // nobody heard the way down: it never comes back above the match
        away = 0;
        const bool addedBoost = std::max (glide, static_cast<double> (base)) > 1.0;
        bool shortPeak = false;
        emitted = frames;
        for (int i = 0; i < frames; ++i)
        {
            if (glide != base) glide = base > glide ? std::min<double> (base, glide * glideUp)
                                                    : std::max<double> (base, glide * glideDown);
            double weight = 0;
            bool audibleFrame = false;
            std::array<double, 2> u {};
            // Real quiet frames still age the rectangular window. Hold the
            // applied gain through silence; the true-peak pass always runs.
            for (int ch = 0; ch < channels; ++ch)
            {
                auto& f = filters[ch];
                const double x = reader.sample (i * channels + ch);
                u[static_cast<size_t> (ch)] = x * glide;
                audibleFrame = audibleFrame || x != 0;
                const auto s = b0 * x + f.shelf1;
                f.shelf1 = b1 * x - a1 * s + f.shelf2;
                f.shelf2 = b2 * x - a2 * s;
                const auto y = s + f.rlb1;
                f.rlb1 = -2 * s - r1 * y + f.rlb2;
                f.rlb2 = s - r2 * y;
                bucket += y * y;
                weight += y * y;
            }
            const bool followFrame=addedBoost?audibleFrame:follow;
            if (++elapsed == tick)
            {
                energy[index] = bucket;
                index = (index + 1) % energy.size();
                elapsed = 0; bucket = 0;
                if (filled < energy.size()) ++filled;
                // Re-sum to avoid cancellation after a single very large input.
                double total = 0;
                for (auto e : energy) total += e;
                const double scaled = total * glide * glide;
                // +10 LU means ten times the matched energy. During startup
                // react only if observed energy alone exceeds the full 3 s budget.
                const double budget = 10.0 * targetEnergy * (tick * energy.size());
                desired = scaled > budget ? std::sqrt (budget / scaled) : 1.0;
                if (followFrame && capped)
                    limited = scaled / (tick * filled) < 0.8912509381337456 * targetEnergy;
                // Only what every one of the last ticks needed: a short peak is the limiter's alone.
                needed[needIndex] = tickNeed;
                needIndex = (needIndex + 1) % sustainTicks;
                sustained = *std::max_element (needed.begin(), needed.end());
                tickNeed = 1;
            }
            // Boost follows actual sample evidence, not a block-wide silence flag.
            if (followFrame)
            {
                loud = std::clamp (desired, loud * down, loud * up);
                peakHold = std::clamp (sustained, peakHold * down, peakHold * peakUp);
                attenuation = std::min (loud, peakHold);
            }
            for (auto& value : u) value *= attenuation;
            AppLookaheadLimiter::Out out;
            const auto peak = limiter.push (u, channels, { weight, attenuation, desired, followFrame }, out,
                                            settledCeiling * attenuation);
            if (peak > ceiling * attenuation) // over the ceiling before the slow gain
                tickNeed = std::min (tickNeed, settledCeiling * attenuation / peak);
            shortPeak = shortPeak || peak > ceiling || (out.real && out.gain < 0.999999);
            for (int ch = 0; ch < 2; ++ch) played[static_cast<size_t> (2 * i + ch)] = out.sample[static_cast<size_t> (ch)];
            applied[static_cast<size_t> (i)] = out.real ? out.meta.attenuation * out.gain : attenuation;
            share[static_cast<size_t> (i)] = out.blend;
            // The deficit shown is that of the gain really applied to the sample now leaving.
            if (out.real)
                peakLoss.frame (out.meta.weight, out.meta.attenuation * out.gain, out.meta.desired,
                                down, up, out.meta.follow);
        }
        peakLoss.endBlock (1.0);
        return limited || attenuation < 0.999999 || shortPeak;
    }

    float peakPowerRatio() const noexcept { return peakLoss.powerRatio(); }
    AppLossFacts lossFacts() const noexcept
    {
        // Loudness first: it is the larger hold. 0.5 dB, the same line as the peak loss.
        const auto power = peakLoss.powerRatio();
        return { power, peakLoss.valid(), loud < 0.9440608762859234 ? AppLimitReason::loudness
                 : power < 1.f ? AppLimitReason::peak : AppLimitReason::none };
    }
    // The App's sound of frame i of the last block: delayed by delaySamples(), limited.
    float output (int ch, int i) const noexcept { return played[static_cast<size_t> (2 * i + ch)]; }
    // Gain on top of the matched base that frame i carries.
    double gain (int i) const noexcept { return applied[static_cast<size_t> (i)]; }
    // App share while the App fades in over A; 0 while the delay line fills, then up to 1.
    double blend (int i) const noexcept { return share[static_cast<size_t> (i)]; }
    int delaySamples() const noexcept { return limiter.delay(); }

    // What would have played next, for the crossfade back to A. "unsent" frames of the last block
    // were computed but never written. Returns the frame count (5 ms), 0 if the App never sounded.
    // The delay line is empty afterwards.
    int drain (float* stereo, int channels, int unsent = 0) noexcept
    {
        if (! limiter.sounded()) return 0;
        const int length = limiter.delay(), kept = std::clamp (unsent, 0, length);
        std::copy (played.begin(), played.begin() + 2 * kept, stereo);
        for (int i = kept; i < length; ++i)
        {
            AppLookaheadLimiter::Out out;
            limiter.push ({}, channels, {}, out, ceiling);
            stereo[2 * i] = out.sample[0];
            stereo[2 * i + 1] = out.sample[1];
        }
        limiter.clear();
        return length;
    }
};
}
