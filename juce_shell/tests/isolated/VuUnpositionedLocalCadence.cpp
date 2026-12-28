#include "../../src/HyphaVuFrameCadence.h"
#include "../../src/HyphaVuLiveTap.h"
#include "../../src/HyphaVuWholeCallback.h"
#include "../VuRectifierOracle.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>
using namespace hypha::hybrid_vu;

int main()
{
    constexpr std::uint64_t origin = 1'000'000'000;
    unsigned tries=0, failures=0;
    double worstGap=0.0, worstFirst=0.0;
    unsigned combinations=0;
    auto check = [&] (bool ok, const char* label)
    {
        ++tries;
        if (!ok && ++failures <= 10) std::cerr << label << '\n';
    };
    for (const int rate : { 44100, 48000, 96000 })
    for (const int frames : { 4096, 8192, 16384, 32768 })
    for (const int channels : { 1, 2 })
    for (const bool remote : { false, true })
    {
        ++combinations;
        LiveTap t;
        t.prepare (rate, frames);
        t.setEnabled (true);
        // A tone starting about halfway into the block. At callback ingress the needle must
        // still show its actual preceding silence, not the already computed terminal state.
        const auto onset = frames / 2;
        std::vector<float> data (static_cast<std::size_t> (frames * channels), 0.0f);
        std::fill (data.begin() + onset * channels, data.end(), 0.40f);
        Vu49SampleCheckpoints peer;
        unsigned wire = 0;
        const bool slices = wantsWholeCallbackSlices (false, 0, frames, frames, false, true, false, rate);
        t.pushWithSlices (data.data(), frames, channels, true, false, 0, origin, remote, slices,
                          [&] (const LiveReading&) { ++wire; }, &peer);
        const auto r = t.reading();
        check (r.coherent && r.feeding && r.checkpointCount > 1, "local observations missing on intact unknown-position playback");
        check (wire == 0 && !peer.valid && peer.used == 0, "this is not an external wire or host presentation clock");
        auto last = 0.0;
        bool ordered = r.checkpointCount > 0;
        for (unsigned p = 1; p < r.checkpointCount; ++p)
        {
            const auto gap = r.checkpoints[p].aheadSeconds - last;
            ordered = ordered && gap > 0.0;
            worstGap = std::max (worstGap, gap);
            last = r.checkpoints[p].aheadSeconds;
        }
        check (ordered, "checkpoint age must increase");
        worstGap = std::max (worstGap, r.aheadSeconds - last);
        check (r.aheadSeconds - last < 1.0 / 30.0, "actual checkpoints must include the end interval");
        NeedleMotionPair n;
        n.setVisible (true); n.accept (r, origin);
        check (n.position (0) == 0.0, "callback ingress shows old silence, not future terminal");
        double first = -1.0;
        for (int tick = 0; tick < 120 && first < 0.0; ++tick)
        {
            n.tick (tick == 0 ? 0.0 : 1.0 / 60.0);
            if (n.position (0) >= 0.008) first = tick / 60.0;
        }
        if (first >= 0) worstFirst = std::max (worstFirst, first - double (onset) / rate);
        check (first >= double (onset) / rate && first - double (onset) / rate <= 0.100,
               "synthetic 60Hz projection reacts after input onset and within 100 ms");
        check (r.needles[0].value > 0, "there was a real terminal needle movement");
        t.interrupt();
        const auto stopped = t.reading();
        check (!stopped.feeding && stopped.checkpointCount == 0, "stopped no stale checkpoint batch");
        n.setVisible (false);
        check (! n.tick (0.02), "closed editor makes no motion dispatch");
        n.setVisible (true);
        n.accept (stopped, origin + 3'000'000'000);
        check (std::abs (n.position (0)) < 1.e-8, "reopen stale input only coasts towards zero");

        // Guard the old safety boundaries: no clock, no playing transport, unknown recording
        // window and malformed asserted positions do not publish timed intermediate points.
        for (int drop=0; drop<4; ++drop)
        {
            LiveTap without;
            without.prepare (rate, frames);
            without.setEnabled (true);
            const bool playing = drop != 1, position = drop == 3, recording = drop == 2;
            const bool initialSlices = wantsWholeCallbackSlices (false, 0, frames, frames, recording, playing, position, rate);
            without.pushWithSlices (data.data(), frames, channels, playing, position,
                std::numeric_limits<std::int64_t>::max(), drop == 0 ? 0 : origin, remote, initialSlices,
                [&] (const LiveReading&) { ++wire; }, &peer);
            check (without.reading().checkpointCount == 0, "negative case must not invent an intermediate timeline");
        }
        check (wire == 0 && !peer.valid, "negative cases did not publish to the external wire");
    }
    // Only the ordinary intact callback has display offsets for the existing v1 wire.
    // It must never issue positioned v49 evidence, even with the editor closed.
    struct RateBlock { int rate, frames; };
    constexpr RateBlock normal[] {
        {48000,64}, {48000,512}, {48000,2048}, {48000,4096}, {96000,512}, {96000,4096}
    };
    for (const auto c : normal)
    {
        LiveTap tap;
        tap.prepare (c.rate, c.frames); // keep the editor closed
        std::vector<float> pcm (static_cast<std::size_t> (c.frames), 0.15f);
        pcm[0] = 0.40f;
        const auto transition = NeedleStep::forSeconds (1.0 / c.rate);
        NeedleState expected;
        RectifierOracle rectified (c.rate); // one stream across the callbacks
        std::array<int, 2> pointsInWindow {};
        std::int64_t previousSample = -1;
        double maxGap = 0.0, maxDb = 0.0;
        bool placed = true;
        auto score = [&] (std::int64_t sample) {
            if (sample < 0 || sample >= 2 * c.rate) return;
            if (previousSample >= 0) {
                placed = placed && sample > previousSample;
                maxGap = std::max (maxGap, static_cast<double> (sample - previousSample) / c.rate);
            }
            previousSample = sample;
            ++pointsInWindow[static_cast<std::size_t> (sample / c.rate)];
        };
        for (int start = 0; start < 2 * c.rate; start += c.frames)
        {
            const auto callback = origin + std::uint64_t (start) * 1'000'000'000 / std::uint64_t (c.rate);
            Vu49SampleCheckpoints v49;
            unsigned inside = 0;
            int applied = 0;
            const auto perSample = [&] (int through) {
                while (applied < through)
                    transition.apply (expected, rectified.push (pcm[static_cast<std::size_t> (applied++)]) * 1.5707963267948966);
            };
            tap.pushWithSlices (pcm.data(), c.frames, 1, true, false, 0, callback, true, true,
                [&] (const LiveReading& point) {
                    const auto through = static_cast<int> (std::llround (point.aheadSeconds * c.rate));
                    placed = placed && through > applied && through < c.frames;
                    if (through > applied && through < c.frames)
                    {
                        perSample (through);
                        maxDb = std::max (maxDb, std::abs (needleDbfs (expected.value) - needleDbfs (point.needles[0].value)));
                    }
                    ++inside;
                    score (start + through);
                }, &v49, true);
            const auto local = tap.reading();
            perSample (c.frames);
            check (local.feeding && !v49.valid && v49.used == 0, "offsets cannot claim project position");
            check (inside <= LiveReading::maxWireIntermediate, "one bounded v1 batch");
            check (inside == 0 || local.checkpointCount == inside + 1, "local and wire use the same interior grid");
            check (std::abs (needleDbfs (expected.value) - needleDbfs (local.needles[0].value)) < 0.01,
                   "terminal is the same per-sample state, not a separate measurement");
            score (start + c.frames);
        }
        check (placed && maxDb < 0.01, "interior points are ordered and sample-accurate");
        check (pointsInWindow[0] >= 30 && pointsInWindow[1] >= 30 && maxGap < 0.100,
               "both full seconds have 30 real wire points with less than 100ms between points");
        std::cout << "rate=" << c.rate << " block=" << c.frames << " points="
                  << pointsInWindow[0] << '/' << pointsInWindow[1] << " max_gap_ms=" << 1000 * maxGap
                  << " max_delta_db=" << maxDb << '\n';
    }
    {
        LiveTap tap;
        constexpr int frames = 4096;
        tap.prepare (48000., frames);
        std::array<float, frames> pcm {};
        for (const auto mode : {0, 1, 2, 3})
        {
            // Existing negative boundaries: recording without a position, clipped or new
            // windows, and transport stopped. Do not create falsely timed interior points.
            const bool playing = mode != 3;
            const bool slices = wantsWholeCallbackSlices (mode == 2, mode == 1 ? 1 : 0,
                frames, frames, mode == 0, playing, false, 48000.);
            unsigned outgoing = 0;
            tap.pushWithSlices (pcm.data(), frames, 1, playing, false, 0, origin, true, slices,
                [&] (const LiveReading&) { ++outgoing; }, nullptr, slices && mode != 0);
            check (outgoing == 0, "ineligible window is still terminal only");
        }
    }
    check (worstGap < 1.0 / 30.0, "maximum modeled raw point spacing remains within 30Hz");
    std::cout << "combinations=" << combinations << " assertions=" << tries << " failures=" << failures
              << " max_point_gap_ms=" << 1000 * worstGap << " max_first_model_ms=" << 1000 * worstFirst << '\n';
    return failures == 0 ? 0 : 1;
}
