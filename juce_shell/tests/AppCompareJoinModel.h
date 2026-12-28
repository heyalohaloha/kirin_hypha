#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

// What POST should write at 48 kHz when the App stays under the ceiling: the App 240 samples late,
// joined to A by a 240-sample linear crossfade, and faded back the same way when the App leaves.
struct AppJoinModel
{
    // Returns whether render() should report that it wrote the block.
    bool block (float a, float app, bool heard, float* expected, int frames)
    {
        constexpr std::size_t lag = 240;
        if (! heard && ! run.empty())
        {
            start = std::clamp ((static_cast<double> (run.size() - 1) - lag) / lag, 0.0, 1.0);
            tail.assign (lag, 0.0f);
            for (std::size_t i = 0; i < std::min (lag, run.size()); ++i) tail[lag - 1 - i] = run[run.size() - 1 - i];
            at = 0;
            run.clear();
        }
        bool faded = false;
        for (int i = 0; i < frames; ++i)
        {
            double out = a;
            if (heard)
            {
                const auto n = run.size();
                run.push_back (app);
                if (n >= lag) out += (run[n - lag] - out) * std::min (1.0, static_cast<double> (n - lag) / lag);
            }
            if (at < tail.size())
            {
                out += (tail[at] - out) * start * (1.0 - static_cast<double> (at) / lag);
                ++at;
                faded = true;
            }
            expected[i] = static_cast<float> (out);
        }
        return heard || faded;
    }
    std::vector<float> run, tail;
    std::size_t at = 0;
    double start = 0;
};
