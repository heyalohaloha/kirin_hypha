#pragma once
// After a fall the model swings below zero. The wire copy keeps the whole batch at zero or
// above, while the in-plug-in needle reads exactly what an untouched tap reads.
static void verifyWatchWireNeedleAfterFall()
{
    using namespace hypha::hybrid_vu;
    constexpr int rate = 48000, frames = 4096;
    for (const int channels : { 1, 2 })
    {
        LiveTap wired, control;
        for (auto* tap : { &wired, &control }) { tap->prepare (rate, frames); tap->setEnabled (true); }
        std::vector<float> input ((size_t) (frames * channels));
        unsigned negativePoints = 0, negativeEnds = 0, packedPoints = 0;
        for (int block = 0; block < 36; ++block)
        {
            std::fill (input.begin(), input.end(), block < 12 ? 0.2f : 0.0f);
            const auto position = static_cast<std::int64_t> (block) * frames;
            const auto stamp = 1'000'000'000ull + static_cast<std::uint64_t> (position) * 1'000'000'000ull / rate;
            std::uint32_t previous = 0;
            wired.pushWithSlices (input.data(), frames, channels, true, true, position, stamp, true, true,
                [&] (const LiveCheckpoint& q) {
                    std::array<std::int32_t, 5> point {};
                    if (q.needles[0].value < 0.0) ++negativePoints;
                    require (packWatchVuPoint (q, channels, point.data()), "a point below zero keeps its batch");
                    require (point[1] >= 0 && point[2] >= 0, "the wire needle never goes below zero");
                    require (point[3] == static_cast<std::int32_t> (q.needles[0].velocity * 100.0),
                             "the wire velocity is the model's own");
                    require (static_cast<std::uint32_t> (point[0]) > previous, "interior offsets stay ordered");
                    previous = static_cast<std::uint32_t> (point[0]);
                    ++packedPoints;
                });
            control.pushWithSlices (input.data(), frames, channels, true, true, position, stamp, true, true,
                [] (const LiveCheckpoint&) {});
            const auto got = wired.readEndpoint();
            const auto plain = control.readEndpoint();
            for (int ch = 0; ch < channels; ++ch)
            {
                require (got.needles[(size_t) ch].value == plain.needles[(size_t) ch].value
                             && got.needles[(size_t) ch].velocity == plain.needles[(size_t) ch].velocity,
                         "exporting does not change the in-plug-in needle");
                require (wireNeedle (got.needles[(size_t) ch].value) >= 0.0, "the exported endpoint is not negative");
            }
            if (got.needles[0].value < 0.0) ++negativeEnds;
        }
        require (packedPoints > 0 && negativePoints > 0 && negativeEnds > 0,
                 "the fixture really crosses below zero, at the endpoint and inside a batch");
    }
    require (std::isnan (wireNeedle (std::numeric_limits<double>::quiet_NaN())), "NaN stays NaN");
    LiveCheckpoint bad;
    std::array<std::int32_t, 5> point {};
    bad.needles[0].value = std::numeric_limits<double>::quiet_NaN();
    require (! packWatchVuPoint (bad, 1, point.data()), "a NaN point is still refused");
    bad.needles[0].value = 65.0;
    require (! packWatchVuPoint (bad, 1, point.data()), "a point above the range is still refused");
}
