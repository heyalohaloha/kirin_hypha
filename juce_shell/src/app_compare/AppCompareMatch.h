#pragma once

#include <algorithm>
#include <array>
#include <limits>
#include <cmath>
#include <cstdint>

namespace hypha::app_compare
{
// Measurement worker input. Both sides use the existing REF K-weighted/gated
// LUFS and true peak estimator over identical window lengths. Do not feed
// capture-provided levels, sample peaks or RF/DAW-alignment guesses here.
struct MatchFacts
{
    double lufs;
    double peakDbtp;
    unsigned windowTicks;
    unsigned gatedBlocks;
    std::uint64_t epoch; // common comparison epoch set by the host
};

enum class MatchStatus { waiting, insufficientHeadroom, ready };

struct MatchPlan
{
    MatchStatus status = MatchStatus::waiting;
    double targetDb = 0.0;
    double safeMaximumDb = 0.0;
    std::uint64_t measuredEpoch = 0;
    double referenceLufs = std::numeric_limits<double>::quiet_NaN();
    MatchFacts reference {}, source {};
    double trimDb = 0.0;
    double shortfallDb() const noexcept
    {
        return status == MatchStatus::insufficientHeadroom
            ? std::max (0.0, referenceLufs - source.lufs - targetDb) : 0.0;
    }
};

inline constexpr unsigned matchWindowTicks = 100; // REF 10 s, 100 ms ticks
inline constexpr unsigned matchMinimumGatedBlocks = 30;
inline constexpr double monitorCeilingDbtp = -1.0;
inline constexpr double matchToleranceLu = 0.5;

inline MatchPlan planMatch (const MatchFacts& a, const MatchFacts& e, std::uint64_t epoch,
                            double monitorTrimDb = 0.0) noexcept
{
    const auto valid = [epoch] (const MatchFacts& f)
    {
        return epoch != 0 && f.epoch == epoch && f.windowTicks == matchWindowTicks
            && f.gatedBlocks >= matchMinimumGatedBlocks && f.gatedBlocks <= f.windowTicks
            && std::isfinite (f.lufs) && f.lufs >= -70.0 && f.lufs <= 24.0
            && std::isfinite (f.peakDbtp) && f.peakDbtp >= -100.0 && f.peakDbtp <= 24.0;
    };
    if (! valid (a) || ! valid (e) || ! std::isfinite (monitorTrimDb))
        return {};
    const auto safe = monitorCeilingDbtp - e.peakDbtp;
    const auto exact = a.lufs - e.lufs;
    const auto automatic = std::min (exact, safe);
    if (std::abs (automatic - exact) > matchToleranceLu)
        return { MatchStatus::insufficientHeadroom, safe, safe, epoch, a.lufs, a, e, monitorTrimDb };
    // Physical A, recording and export never receive this trim. Its caller
    // may show a nonzero manual offset separately, not as automatic equality.
    return { MatchStatus::ready, std::min (safe, automatic + std::clamp (monitorTrimDb, -3.0, 3.0)),
             safe, epoch, a.lufs, a, e, monitorTrimDb };
}

inline bool admissiblePlan (const MatchPlan& plan, std::uint64_t epoch) noexcept
{
    // Do not admit positive gain merely because a caller supplied a matching
    // maximum. Re-derive both numbers from the measured facts of this epoch.
    if (plan.measuredEpoch != epoch || plan.status == MatchStatus::waiting) return false;
    const auto checked = planMatch (plan.reference, plan.source, epoch, plan.trimDb);
    return checked.status == plan.status && checked.referenceLufs == plan.referenceLufs
        && checked.targetDb == plan.targetDb && checked.safeMaximumDb == plan.safeMaximumDb
        && plan.targetDb <= plan.safeMaximumDb;
}

struct MatchSlew
{
    static constexpr double downPerSecond = 120.0, upPerSecond = 12.0;
    void clear() noexcept { epoch = 0; gainDb = 0.0; }

    // One call per rendered E frame. Prime while E is inaudible; the owning
    // monitor also crossfades A/E when admitting or retiring E.
    bool prepare (const MatchPlan& plan, std::uint64_t nextEpoch) noexcept
    {
        if (! admissiblePlan (plan, nextEpoch))
        {
            clear();
            return false;
        }
        epoch = nextEpoch;
        gainDb = plan.targetDb;
        return true;
    }

    bool advance (const MatchPlan& plan, std::uint64_t currentEpoch, unsigned sampleRate) noexcept
    {
        if (epoch != currentEpoch || sampleRate == 0 || ! admissiblePlan (plan, currentEpoch)
            || ! std::isfinite (gainDb) || gainDb > plan.safeMaximumDb)
        {
            clear();
            return false; // A until a new admission explicitly primes E
        }
        const double down = downPerSecond / sampleRate, up = upPerSecond / sampleRate;
        gainDb = std::min (plan.safeMaximumDb, gainDb + std::clamp (plan.targetDb - gainDb, -down, up));
        return true;
    }

    std::uint64_t epoch = 0;
    double gainDb = 0.0;
};

// Display-only true-peak loss, using the same K-weighted frame energies.
// The shadow gain follows the existing loudness guard but never the peak
// rescue. A and the render envelope are neither read back nor changed here.
template<int maxFrames>
class AppPeakLoss final
{
    struct Energy { double withoutPeak {}, withPeak {}; unsigned frames {}; };
    static constexpr double lossThreshold = 0.8912509381337456; // 0.5 dB power ratio
    // On the three supported rates a block spans at most this many 10 ms bins.
    std::array<Energy, maxFrames / 441 + 2> segments {};
    std::array<Energy, 300> window {};
    Energy partial {};
    unsigned tick {}, elapsed {}, segment {}, filled {}, index {};
    double shadow = 1;
    float power = 1;
public:
    void configure (unsigned rate) noexcept
    {
        tick = rate == 44100 || rate == 48000 || rate == 96000 ? rate / 100 : 0;
        reset();
    }
    void reset() noexcept
    {
        window = {};
        partial = {};
        elapsed = segment = filled = index = 0;
        shadow = power = 1;
    }
    void frame (double weight, double applied, double desired, double down, double up, bool follow) noexcept
    {
        if (! tick) return;
        if (follow) shadow = std::clamp (desired, shadow * down, shadow * up);
        auto& bin = segments[segment];
        if (! bin.frames) bin = {};
        bin.withoutPeak += weight * shadow * shadow;
        bin.withPeak += weight * applied * applied;
        ++bin.frames;
        if (++elapsed == tick) { ++segment; elapsed = 0; }
    }
    void endBlock (double peakScale) noexcept
    {
        bool updates = false;
        for (auto& bin : segments)
        {
            if (! bin.frames) continue;
            partial.withoutPeak += bin.withoutPeak;
            partial.withPeak += bin.withPeak * (peakScale * peakScale);
            partial.frames += bin.frames;
            bin.frames = 0;
            if (partial.frames != tick) continue;
            window[index] = partial;
            index = (index + 1) % window.size();
            filled = std::min (filled + 1, static_cast<unsigned> (window.size()));
            partial = {};
            updates = true;
        }
        segment = 0;
        if (! updates || filled != window.size()) return;
        double noPeak = 0, withPeak = 0;
        unsigned limitedBins = 0;
        for (const auto& bin : window)
        {
            noPeak += bin.withoutPeak;
            withPeak += bin.withPeak;
            limitedBins += bin.withPeak < lossThreshold * bin.withoutPeak;
        }
        // Avoid presenting an isolated transient as a sustained deficit;
        // at least 300 ms of limited signal must contribute to the 3 s window.
        power = limitedBins >= 30 && noPeak > 0 && withPeak < lossThreshold * noPeak
            ? static_cast<float> (std::max (withPeak / noPeak, 1e-12)) : 1.f;
    }
    float powerRatio() const noexcept { return power; }
};

// Render-thread monitor. Fixed state only: 3 s of K-weighted energies,
// the finite tail of the TP interpolator and one block of gain coefficients.
// No PCM history or extra delay. A is never changed.
template<int maxFrames>
class AppMonitor final
{
    struct Filter
    {
        double shelf1 {}, shelf2 {}, rlb1 {}, rlb2 {};
    };
    using Tail = std::array<std::array<double, 48>, 2>;
    Tail tail {};
    AppPeakLoss<maxFrames> peakLoss;
    std::array<Filter, 2> filters {};
    std::array<double, 48> fir {};
    std::array<double, 300> energy {}; // 300 consecutive 10 ms sums, no loudness gate
    std::array<double, maxFrames> envelope {};
    double b0 {}, b1 {}, b2 {}, a1 {}, a2 {}, r1 {}, r2 {};
    double bucket = 0, attenuation = 1, desired = 1, up = 1, down = 1;
    unsigned elapsed = 0, index = 0, filled = 0, tick = 0;
    int phases = 4;
    bool limited = false, primed = false;
public:
    // Same shelf and RLB as ReferenceTargetLoudnessWindow::KWeighting.
    // The isolated wire-only target cannot link the REF/FFI headers.
    void configure (unsigned rate) noexcept
    {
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
        tick = rate / 100;
        up = std::pow (10.0, MatchSlew::upPerSecond / (20.0 * rate));
        down = std::pow (10.0, -MatchSlew::downPerSecond / (20.0 * rate));
        // Pinned ebur128: 48-point Hann-windowed sinc, 4x below 96k, 2x at 96k.
        phases = rate < 96000 ? 4 : 2;
        for (int j = 0; j < 48; ++j)
        {
            const auto x = (j - 24) * pi / phases;
            fir[j] = static_cast<float> ((0.5 - 0.5 * std::cos (2 * pi * j / 48))
                                        * (j == 24 ? 1.0 : std::sin (x) / x));
        }
    }

    void reset() noexcept
    {
        if (! primed) return;
        peakLoss.reset();
        filters = {};
        energy = {};
        tail = {};
        primed = false;
        attenuation = desired = 1;
        bucket = 0;
        elapsed = index = filled = 0;
    }

    // PCM continuity is shorter-lived than the selected MATCH. A missing
    // block resets only filter/tail memory, not measured energy or safe gain.
    void discontinuePcm() noexcept
    {
        filters = {};
        tail = {};
    }

    template<class Reader>
    bool inspect (const Reader& reader, int frames, int channels, float base,
                  double targetEnergy, bool capped, bool follow = true) noexcept
    {
        if (! primed) { limited = capped; primed = true; }
        for (int i = 0; i < frames; ++i)
        {
            double weight = 0;
            // Real quiet frames still age the rectangular window. Hold the
            // applied gain through silence; the true-peak pass always runs.
            for (int ch = 0; ch < channels; ++ch)
            {
                auto& f = filters[ch];
                const double x = reader.sample (i * channels + ch);
                const auto s = b0 * x + f.shelf1;
                f.shelf1 = b1 * x - a1 * s + f.shelf2;
                f.shelf2 = b2 * x - a2 * s;
                const auto y = s + f.rlb1;
                f.rlb1 = -2 * s - r1 * y + f.rlb2;
                f.rlb2 = s - r2 * y;
                bucket += y * y;
                weight += y * y;
            }
            if (++elapsed == tick)
            {
                energy[index] = bucket;
                index = (index + 1) % energy.size();
                elapsed = 0; bucket = 0;
                if (filled < energy.size()) ++filled;
                // Re-sum to avoid cancellation after a single very large input.
                double total = 0;
                for (auto e : energy) total += e;
                const double scaled = total * base * base;
                // +10 LU means ten times the matched energy. During startup
                // react only if observed energy alone exceeds the full 3 s budget.
                const double budget = 10.0 * targetEnergy * (tick * energy.size());
                desired = scaled > budget ? std::sqrt (budget / scaled) : 1.0;
                if (follow && capped)
                    limited = scaled / (tick * filled) < 0.8912509381337456 * targetEnergy;
            }
            if (follow) attenuation = std::clamp (desired, attenuation * down, attenuation * up);
            envelope[i] = base * attenuation;
            peakLoss.frame (weight, attenuation, desired, down, up, follow);
        }

        // Solve |previous + scale * this block| <= ceiling for every phase.
        // Include zero extension so even a final block has a safe tail. A
        // tiny descending reserve there leaves room for any following block.
        constexpr double ceiling = 0.8912; // just under -1 dBTP, allowing float rounding
        const auto taps = 48 / phases;
        double scale = 1;
        Tail outgoing {};
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < frames + taps - 1; ++i)
            {
                double contribution[4] {};
                for (int lag = std::max (0, i - frames + 1); lag <= std::min (i, taps - 1); ++lag)
                {
                    const auto pos = i - lag;
                    const auto x = reader.sample (pos * channels + ch) * envelope[pos];
                    for (int p = 0; p < phases; ++p)
                        contribution[p] += x * fir[lag * phases + p];
                }
                const auto limit = i < frames ? ceiling : ceiling - (i - frames + 1) * 0.00002;
                for (int p = 0; p < phases; ++p)
                {
                    const auto old = i < taps - 1 ? tail[ch][i * phases + p] : 0.0;
                    const auto x = contribution[p];
                    if (old + x * scale > limit && x > 0) scale = (limit - old) / x;
                    if (old + x * scale < -limit && x < 0) scale = (-limit - old) / x;
                    if (i >= frames) outgoing[ch][(i - frames) * phases + p] = x;
                }
            }
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < 48 - phases; ++i)
                outgoing[ch][i] = scale * outgoing[ch][i]
                                + (i + frames * phases < 48 - phases ? tail[ch][i + frames * phases] : 0.0);
        tail = outgoing;
        // A peak cannot wait for a slew ramp. Apply the same rescue to both
        // channels now and carry its final gain into the slow release.
        if (scale < 1)
        {
            for (int i = 0; i < frames; ++i) envelope[i] *= scale;
            attenuation *= scale;
        }
        peakLoss.endBlock (scale);
        return limited || attenuation < 0.999999;
    }

    float peakPowerRatio() const noexcept { return peakLoss.powerRatio(); }
    float output (float sample, int i) const noexcept { return static_cast<float> (sample * envelope[i]); }
};
}
