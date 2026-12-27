#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

// Test-only reference for the needle's rectifier (B-12470: the needle rectifies the 4x / 2x
// interpolated input, so it reads four input samples later than the raw |x|). Written from the filter's
// definition, not from the product table: 8-point cardinal sinc, Kaiser beta 4 radius 4, each phase
// normalised to sum 1; phases 0, 1/4, 1/2, 3/4 up to 48 kHz, 0 and 1/2 up to 96 kHz, |x| above.
struct RectifierOracle
{
    int factor;
    std::array<std::array<double, 8>, 4> h {};
    std::array<double, 8> past {};
    static double bessel0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k) { term *= x * x / (4.0 * k * k); sum += term; }
        return sum;
    }
    explicit RectifierOracle (int rate) : factor (rate <= 48000 ? 4 : rate <= 96000 ? 2 : 1)
    {
        constexpr double pi = 3.14159265358979323846;
        for (int p = 0; p < 4; ++p)
        {
            double total = 0.0;
            for (int t = 0; t < 8; ++t)
            {
                const double x = t - 3 - p * 0.25, edge = std::max (0.0, 1.0 - x * x / 16.0);
                const double sinc = x == 0.0 ? 1.0 : std::sin (pi * x) / (pi * x);
                h[(size_t) p][(size_t) t] = sinc * bessel0 (4.0 * std::sqrt (edge)) / bessel0 (4.0);
                total += h[(size_t) p][(size_t) t];
            }
            for (auto& value : h[(size_t) p]) value /= total;
        }
    }
    int delaySamples() const { return factor == 1 ? 0 : 4; }
    double push (double sample)
    {
        if (factor == 1) return std::abs (sample);
        std::copy (past.begin() + 1, past.end(), past.begin());
        past[7] = sample;
        double sum = 0.0;
        for (int p = 0; p < 4; p += 4 / factor)
        {
            // Around the centre sample, so a constant input is exactly itself.
            double y = 0.0;
            for (int t = 0; t < 8; ++t) y += h[(size_t) p][(size_t) t] * (past[(size_t) t] - past[3]);
            sum += std::abs (past[3] + y);
        }
        return sum / factor;
    }
};

// The needle after that rectified sequence, from the analytic step response of every change.
struct NeedleOracle
{
    RectifierOracle rectifier;
    int rate, n = 0;
    double last = 0.0;
    std::vector<std::pair<int, double>> changes;
    explicit NeedleOracle (int sampleRate) : rectifier (sampleRate), rate (sampleRate) {}
    double push (double sample, double (*response) (double))
    {
        const double value = rectifier.push (sample);
        if (value != last) changes.push_back ({ n, value - last });
        last = value;
        ++n;
        double y = 0.0;
        for (const auto& change : changes) y += change.second * response (static_cast<double> (n - change.first) / rate);
        return y;
    }
};
