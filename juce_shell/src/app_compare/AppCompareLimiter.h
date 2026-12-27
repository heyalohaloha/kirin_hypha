#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hypha::app_compare
{
// True peak of the interval between sample m and m + 1, read "halfTaps" samples behind the newest one.
// Two readings, the larger wins: the product meter's (48-point Hann sinc, 4x, ebur128) and a finer
// one (2 * halfTaps per phase, 8x, Kaiser) for the peaks the meter's points step over.
template<int halfTaps>
class AppPeakDetector final
{
public:
    static constexpr int half = halfTaps;
    static_assert (half >= 24); // the meter's 12 samples have to fit behind the interval

    // Allocation free. Call once per rate, then clear().
    void configure() noexcept
    {
        const auto pi = std::acos (-1.0);
        for (int j = 0; j < 48; ++j)
        {
            const auto x = (j - 24) * pi / 4;
            meter[static_cast<size_t> (j)] = static_cast<float> ((0.5 - 0.5 * std::cos (2 * pi * j / 48))
                                                                 * (j == 24 ? 1.0 : std::sin (x) / x));
        }
        const auto bessel = [] (double x) {
            double term = 1, sum = 1;
            for (int k = 1; k < 32; ++k) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; }
            return sum;
        };
        reach = 1;
        design (fine, bessel);
        design (brief, bessel);
        for (int p = 0; p < 4; ++p)
        {
            double sum = 0;
            for (int lag = 0; lag < 12; ++lag) sum += std::abs (meter[static_cast<size_t> (lag * 4 + p)]);
            reach = std::max (reach, sum);
        }
    }

    void clear() noexcept { history = {}; at = 0; quiet = window; }

    // Returns the true peak of the interval, or 0 when no sample near it could reach "floor".
    double push (const std::array<double, 2>& value, int channels, double floor) noexcept
    {
        at = (at + 1) % window;
        bool loud = false;
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto x = ch < channels ? value[static_cast<size_t> (ch)] : 0.0;
            history[static_cast<size_t> (ch)][static_cast<size_t> (at)] = x;
            history[static_cast<size_t> (ch)][static_cast<size_t> (at + window)] = x;
            loud = loud || std::abs (x) * reach > floor;
        }
        quiet = loud ? 0 : std::min (quiet + 1, static_cast<int> (window));
        if (quiet >= window) return 0;
        double top = 0;
        for (int ch = 0; ch < channels; ++ch)
        {
            const auto* newest = history[static_cast<size_t> (ch)].data() + at + window;
            const auto* first = newest - (2 * half - 1); // sample m - half + 1
            const auto sum = read (first, fine);
            // Near Nyquist a short filter can read higher than a long one: the larger of the two counts.
            if constexpr (halfTaps > 24)
                for (const auto x : read (first + half - 24, brief)) top = std::max (top, std::abs (x));
            std::array<double, 4> points {};
            const auto* last = newest - (half - 6); // the meter's interval ends at sample m + 6
            for (int lag = 0; lag < 12; ++lag)
                for (int p = 0; p < 4; ++p) points[static_cast<size_t> (p)] += last[-lag] * meter[static_cast<size_t> (lag * 4 + p)];
            top = std::max (top, std::abs (first[half - 1]));
            for (const auto x : sum) top = std::max (top, std::abs (x));
            for (const auto x : points) top = std::max (top, std::abs (x));
        }
        return top;
    }

    void scale (double by) noexcept
    {
        for (auto& channel : history) for (auto& x : channel) x *= by;
    }

private:
    template<size_t taps> using Kernel = std::array<std::array<double, 8>, taps>; // [tap][phase 1..7, 0 unused]

    // Kaiser-windowed sinc at the seven points between the two middle samples.
    template<size_t taps, class Bessel>
    void design (Kernel<taps>& kernel, const Bessel& bessel) noexcept
    {
        const auto pi = std::acos (-1.0);
        const int side = static_cast<int> (taps) / 2;
        for (int p = 1; p < 8; ++p)
        {
            double sum = 0;
            for (int t = 0; t < 2 * side; ++t)
            {
                const auto d = t - (side - 1) - p / 8.0; // never zero between two samples
                const auto edge = d / side;
                const auto h = std::sin (pi * d) / (pi * d)
                             * bessel (7.0 * std::sqrt (std::max (0.0, 1.0 - edge * edge))) / bessel (7.0);
                kernel[static_cast<size_t> (t)][static_cast<size_t> (p - 1)] = h;
                sum += std::abs (h);
            }
            reach = std::max (reach, sum);
        }
    }

    // Every phase advances together, one input sample at a time (the compiler vectorizes it).
    template<size_t taps>
    static std::array<double, 8> read (const double* from, const Kernel<taps>& kernel) noexcept
    {
        std::array<double, 8> sum {};
        for (size_t t = 0; t < taps; ++t)
            for (size_t p = 0; p < 8; ++p) sum[p] += from[t] * kernel[t][p];
        return sum;
    }

    static constexpr int window = 2 * halfTaps + 16;
    std::array<std::array<double, 2 * window>, 2> history {};
    Kernel<2 * halfTaps> fine {};
    Kernel<48> brief {};
    std::array<double, 48> meter {};
    double reach = 1;
    int at = 0, quiet = window;
};

// Look-ahead true peak limiter for the App's sound only. It delays by 5 ms (also the material of the
// switch crossfade), lowers both channels together around a short peak over about 1 ms before it, and
// comes back within about 50 ms. No sample is ever set to zero on its own. Fixed storage only.
class AppLookaheadLimiter final
{
public:
    static constexpr int maxDelay = 960; // 5 ms at 192 kHz
    // -1.10 dBTP inside, so that the output reads -1.00 or lower on the meter and on an independent 8x sinc.
    static constexpr double ceiling = 0.8810;
    // The input is read with a long filter (white noise needs 160 taps to stay within that 0.1 dB); the
    // look at what was really written only has rounding and the moving gain to catch.
    static constexpr int inputHalf = 80, outputHalf = 24;

    struct Meta { double weight {}, attenuation = 1, desired = 1; bool follow {}; };
    struct Out
    {
        std::array<float, 2> sample {};
        double gain = 1;  // this limiter's own, on top of what the input already carries
        double blend = 0; // App share of the A to App crossfade, 0 while the delay line fills
        Meta meta {};
        bool real = false;
    };

    void configure (unsigned rate) noexcept
    {
        const auto hz = std::min (192000u, std::max (8000u, rate));
        length = 2 * static_cast<int> (std::llround (hz * 0.0025));
        stage = std::max (2, static_cast<int> (std::llround (hz * 0.0005))); // two of these: 1 ms attack
        release = 1.0 - std::exp (-1.0 / (0.01 * hz)); // 10 ms time constant: back in about 50 ms
        input.configure();
        output.configure();
        clear();
    }

    void clear() noexcept
    {
        input.clear();
        output.clear();
        for (auto& channel : pcm) channel = {};
        for (auto& channel : limited) channel = {};
        gains = {};
        metas = {};
        first.fill (1.0);
        second.fill (1.0);
        firstSum = secondSum = stage;
        firstAt = secondAt = 0;
        head = tail = 0;
        held = carry = 1;
        count = 0;
    }

    int delay() const noexcept { return length; }
    // True once a delayed App sample has really left the limiter.
    bool sounded() const noexcept { return count > length; }

    // One frame in, one frame (5 ms older) out. Returns the true peak of the newest complete
    // interval of the input, 0 when it cannot reach "floor".
    double push (const std::array<double, 2>& u, int channels, const Meta& meta, Out& out,
                 double floor) noexcept
    {
        const auto n = count++;
        const auto slot = static_cast<size_t> (n & mask);
        for (int ch = 0; ch < 2; ++ch) pcm[static_cast<size_t> (ch)][slot] = ch < channels ? u[static_cast<size_t> (ch)] : 0.0;
        metas[slot] = meta;
        const auto peak = input.push (u, channels, std::min (floor, ceiling));
        // Lowest need over every interval this gain may still be averaged across.
        const double need = peak > ceiling ? ceiling / peak : 1.0;
        const int width = 2 * inputHalf + 2 * stage;
        while (tail != head && needs[static_cast<size_t> ((tail - 1) & queueMask)] >= need) --tail;
        needs[static_cast<size_t> (tail & queueMask)] = need;
        born[static_cast<size_t> (tail & queueMask)] = n;
        ++tail;
        while (born[static_cast<size_t> (head & queueMask)] <= n - width) ++head;
        // Down at once, back slowly; then smoothed by two equal moving averages.
        held = std::min (needs[static_cast<size_t> (head & queueMask)], held + (1.0 - held) * release);
        if (1.0 - held < 1.0e-5) held = 1;
        const auto smooth = [this] (auto& ring, double& sum, int& at, double value) {
            sum += value - ring[static_cast<size_t> (at)];
            ring[static_cast<size_t> (at)] = value;
            at = (at + 1) % stage;
            return sum / stage;
        };
        double gain = smooth (second, secondSum, secondAt, smooth (first, firstSum, firstAt, held));
        if (gain > 1.0 - 1.0e-9) gain = 1;
        const auto k = n - (2 * inputHalf + 2 * stage - 2);
        if (k >= 0) shape (k, n, channels, gain);

        const auto e = n - length;
        out = {};
        if (e < 0) return peak;
        const auto from = static_cast<size_t> (e & mask);
        for (int ch = 0; ch < channels; ++ch)
            out.sample[static_cast<size_t> (ch)] = static_cast<float> (limited[static_cast<size_t> (ch)][from]);
        out.gain = gains[from];
        out.meta = metas[from];
        out.blend = std::min (1.0, static_cast<double> (e) / length);
        out.real = true;
        return peak;
    }

private:
    // Apply the gain to sample k, then look once more at what will really be played. What rounding
    // and a moving gain leave above the ceiling comes out of everything not yet sent, together.
    void shape (std::int64_t k, std::int64_t n, int channels, double gain) noexcept
    {
        carry += (1.0 - carry) * release;
        if (1.0 - carry < 1.0e-6) carry = 1;
        const auto slot = static_cast<size_t> (k & mask);
        std::array<double, 2> y {};
        for (int ch = 0; ch < channels; ++ch)
            y[static_cast<size_t> (ch)] = limited[static_cast<size_t> (ch)][slot]
                = pcm[static_cast<size_t> (ch)][slot] * gain * carry;
        gains[slot] = gain * carry;
        const auto peak = output.push (y, channels, ceiling);
        if (peak <= ceiling) return;
        const auto by = ceiling / peak;
        for (auto at = std::max<std::int64_t> (0, n - length); at <= k; ++at)
        {
            const auto i = static_cast<size_t> (at & mask);
            for (auto& channel : limited) channel[i] *= by;
            gains[i] *= by;
        }
        output.scale (by);
        carry *= by;
    }

    static constexpr int ring = 1024, mask = ring - 1, queue = 512, queueMask = queue - 1, maxStage = 96;
    static_assert (ring > maxDelay && queue > 2 * inputHalf + 2 * maxStage);
    AppPeakDetector<inputHalf> input;
    AppPeakDetector<outputHalf> output;
    std::array<std::array<double, ring>, 2> pcm {}, limited {};
    std::array<double, ring> gains {};
    std::array<Meta, ring> metas {};
    std::array<double, queue> needs {};
    std::array<std::int64_t, queue> born {};
    std::array<double, maxStage> first {}, second {};
    double firstSum = 0, secondSum = 0, held = 1, carry = 1, release = 0;
    std::int64_t count = 0;
    std::uint32_t head = 0, tail = 0;
    int length = 240, stage = 24, firstAt = 0, secondAt = 0;
};
}
