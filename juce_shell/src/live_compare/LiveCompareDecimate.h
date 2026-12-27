#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

namespace hypha::live_compare
{
// Two cascaded box averages of `factor` samples, then every factor-th sample: a coarse low-pass
// that treats PRE and POST alike. One channel of the interleaved stereo. A window that holds only
// zeros gives exactly zero: the running sum otherwise keeps the rounding of an earlier loud window.
inline std::vector<float> decimate (const std::vector<float>& stereo, std::size_t channel, int factor)
{
    const auto frames = stereo.size() / 2;
    const auto step = static_cast<std::size_t> (factor);
    const auto present = [] (double value) { return std::fpclassify (value) != FP_ZERO; };
    std::vector<double> once (frames), twice (frames);
    double sum = 0.0;
    std::size_t nonzero = 0;
    for (std::size_t i = 0; i < frames; ++i)
    {
        const double next = stereo[i * 2 + channel];
        sum += next;
        if (present (next)) ++nonzero;
        if (i >= step)
        {
            const double old = stereo[(i - step) * 2 + channel];
            sum -= old;
            if (present (old)) --nonzero;
        }
        if (nonzero == 0) sum = 0.0;
        once[i] = sum / factor;
    }
    sum = 0.0;
    nonzero = 0;
    for (std::size_t i = 0; i < frames; ++i)
    {
        sum += once[i];
        if (present (once[i])) ++nonzero;
        if (i >= step)
        {
            const auto old = once[i - step];
            sum -= old;
            if (present (old)) --nonzero;
        }
        if (nonzero == 0) sum = 0.0;
        twice[i] = sum / factor;
    }
    std::vector<float> out (frames / step);
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<float> (twice[i * step + step - 1]);
    return out;
}
}
