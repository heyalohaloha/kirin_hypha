#pragma once
// 針の積分をまとめて回しても、1 標本ずつ回した時と 1 bit も違わないこと。測定の窓の interleave も同じ順と値。
#include "../src/HyphaHostMeasurementWindow.h"
#include "../src/HyphaVuLiveTap.h"
#include <cstring>
#include <vector>

inline void verifyLiveTapBits()
{
    using namespace hypha::hybrid_vu;
    const auto same = [] (const NeedleState& a, const NeedleState& b)
    { return std::memcmp (&a, &b, sizeof (NeedleState)) == 0; };
    for (int rate : { 48000, 96000, 192000 })
        for (int channels : { 1, 2, 4 })
        {
            const int tapped = std::min (channels, 2), frames = 8192; // long enough to publish slices at 192 kHz too
            LiveTap tap; tap.prepare (rate, 512); tap.setEnabled (true); // shorter than the block: several rectifier chunks
            RectifierBlock rectifier; rectifier.prepare (rate, 512);
            const auto step = NeedleStep::forSeconds (1.0 / rate);
            std::array<NeedleState, 2> expected {};
            std::uint64_t stamp = 1'000'000'000u;
            for (int block = 0; block < 4; ++block)
            {
                std::vector<float> pcm (static_cast<size_t> (frames * channels));
                for (size_t i = 0; i < pcm.size(); ++i)
                    pcm[i] = static_cast<float> (static_cast<int> ((i * 7919u + static_cast<size_t> (block) * 131u) % 2001u) - 1000) / 900.0f;
                std::vector<std::array<NeedleState, 2>> trajectory;
                for (int start = 0; start < frames; start += 512)
                {
                    if (! rectifier.bypass()) rectifier.feed (pcm.data() + static_cast<size_t> (start * channels), 512, channels, tapped);
                    for (int f = 0; f < 512; ++f)
                    {
                        for (int c = 0; c < tapped; ++c)
                        {
                            const float m = rectifier.bypass() ? std::abs (pcm[static_cast<size_t> ((start + f) * channels + c)]) : rectifier.chunk (c)[f];
                            step.apply (expected[static_cast<size_t> (c)], m < 1.0e-30f ? 0.0 : static_cast<double> (m) * 1.5707963267948966);
                        }
                        trajectory.push_back (expected);
                    }
                }
                size_t at = 0, points = 0;
                bool onPath = true;
                double origin = 0.0; // the published time of a slice names the same sample as its state
                tap.pushWithSlices (pcm.data(), frames, channels, true, true, block * frames, stamp, true, true,
                    [&] (const LiveCheckpoint& q) noexcept
                    {
                        while (at < trajectory.size() && ! (same (q.needles[0], trajectory[at][0]) && same (q.needles[1], trajectory[at][1]))) ++at;
                        const double offset = q.aheadSeconds * rate - static_cast<double> (at + 1);
                        if (points == 0) origin = offset;
                        onPath = onPath && at < trajectory.size() && std::abs (offset - origin) < 0.5;
                        ++points;
                    });
                const auto reading = tap.reading();
                require (onPath && points != 0, "every published slice is a sample-by-sample state, bit for bit");
                require (same (reading.needles[0], expected[0]) && same (reading.needles[1], expected[1]),
                         "the needle after a block equals sample-by-sample integration, bit for bit");
                stamp += static_cast<std::uint64_t> (static_cast<double> (frames) * 1.0e9 / rate);
            }
        }
    {
        LiveTap tap; tap.prepare (48000.0, 64); tap.setEnabled (true);
        std::vector<float> wild (64), quiet (64, 0.5f);
        for (size_t i = 0; i < wild.size(); ++i) wild[i] = i % 2 == 0 ? 3.0e38f : -3.0e38f;
        tap.pushWithSlices (wild.data(), 64, 1, true, true, 0, 1'000'000'000u, false, false, [] (const LiveCheckpoint&) noexcept {});
        tap.pushWithSlices (quiet.data(), 64, 1, true, true, 64, 1'001'333'333u, false, false, [] (const LiveCheckpoint&) noexcept {});
        const auto after = tap.reading();
        require (std::isfinite (after.needles[0].value) && std::isfinite (after.needles[0].velocity),
                 "a finite input that overflows the rectifier does not leave the needle at NaN");
    }
    struct Buffer
    {
        std::vector<float> a, b;
        int getNumChannels() const { return 2; }
        int getNumSamples() const { return static_cast<int> (a.size()); }
        const float* getReadPointer (int c) const { return c == 0 ? a.data() : b.data(); }
    } buffer { { 0.5f, -0.0f, 1.0e-41f, -3.0f, 2.0f }, { -1.0f, 0.25f, 0.0f, 7.0f, -0.0f } };
    std::vector<float> scratch (8, 9.0f);
    const float wanted[] { -0.0f, 0.25f, 1.0e-41f, 0.0f, -3.0f, 7.0f, 9.0f, 9.0f };
    require (hypha::copyHostMeasurementWindow (buffer, 1, 4, 3, scratch.data(), scratch.size())
             && std::memcmp (scratch.data(), wanted, sizeof (wanted)) == 0,
             "the measurement window keeps interleave order and every bit, and writes nothing beyond it");
    std::cout << "needle runs and measurement window: bit identical PASS\n";
}
