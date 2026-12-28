#pragma once
#include "../src/HyphaVu49SampleCheckpoints.h"

static void verifyWatchV2AtExactFrames()
{
    using namespace hypha::hybrid_vu;
    for (const int rate : { 44100, 48000, 96000 })
        for (const int frames : { 16384, 32768 })
            for (const int channels : { 1, 2 })
            {
                LiveTap tap;
                tap.prepare (rate, frames);
                tap.setEnabled (true);
                std::vector<float> input (frames * channels, .0f);
                for (int n = frames * 3 / 5; n < frames; ++n)
                    for (int ch = 0; ch < channels; ++ch) input[n * channels + ch] = .1f * (ch + 1);
                Vu49SampleCheckpoints batch;
                const std::uint64_t interval = frames * 1000000000ull / rate;
                std::uint64_t previousEpoch = 0;
                for (const int run : { 0, 1, 2 })
                {
                    const int first = (run == 2 ? 7 : run) * frames;
                    tap.pushWithSlices (input.data(), frames, channels, true, true, first,
                        1000000000ull + interval * run, true, true,
                        [] (const LiveReading&) noexcept {}, &batch);
                    require (batch.valid && batch.used == 49 && batch.firstFrame == static_cast<unsigned> (first)
                        && batch.points[0][0] == 0 && batch.renderCallbackNanos == 1000000000ull + interval * run,
                        "49 physical observations and a separately captured terminal");
                    require (!run || (run == 2 ? batch.generation > previousEpoch : batch.generation == previousEpoch),
                        "seek invalidates generation, linear callbacks share generation");
                    previousEpoch = batch.generation;
                    int maxGap = 0;
                    for (int p = 0; p < batch.used; ++p)
                    {
                        const auto& row = batch.points[static_cast<std::size_t> (p)];
                        require (row[0] == p * frames / 49 && row[1] >= 0
                            && (channels == 2 || (row[2] == 0 && row[4] == 0)),
                            "exact frame positions, clamped visible needle, and mono has no right channel");
                        if (p) maxGap = std::max (maxGap, row[0] - batch.points[static_cast<std::size_t> (p - 1)][0]);
                    }
                    maxGap = std::max (maxGap, frames - batch.points.back()[0]);
                    require (batch.end[0] == static_cast<int> (std::max (0.0, tap.reading().needles[0].value) * 10000.0),
                        "end is the final real oscillator state, not a repeated interior checkpoint");
                    require (maxGap * 30 < rate, "the dense distinct sample positions support >30 Hz");
                    if (!run) std::cout << "exact\t" << rate << '\t' << frames << '\t' << channels
                                       << "\t49\t" << 1.e3 * maxGap / rate << '\n';
                }
                tap.pushWithSlices (input.data(), frames, channels, false, true, 0,
                    1000000000ull + interval * 3, true, true,
                    [] (const LiveReading&) noexcept {}, &batch);
                require (! batch.valid && batch.used == 0, "stop cannot reuse a 49-point block");
            }
}

static void verifyReaperVariableCallbacks()
{
    using namespace hypha::hybrid_vu;
    LiveTap tap;
    tap.prepare (48000, 32768);
    tap.setEnabled (true);
    std::vector<float> pcm (32768 * 2, 0.1f);
    Vu49SampleCheckpoints batch;
    std::uint64_t time = 1'000'000'000, previous = 0;
    int position = 0;
    for (int frames : { 512, 16384, 32768, 64, 16384 })
    {
        const bool large = frames >= 16384;
        tap.pushWithSlices (pcm.data(), frames, 2, true, true, position, time, true, true,
                            [] (const LiveReading&) noexcept {}, large ? &batch : nullptr);
        const auto before = tap.reading();
        require (before.feeding && before.wallNanos == time, "the new PCM supplies this timestamp");
        if (large)
        {
            require (batch.valid && batch.used == 49 && batch.firstFrame == static_cast<unsigned> (position),
                     "large callback owns its own timed checkpoints");
            if (previous)
                require (frames == 32768 ? batch.generation == previous : batch.generation > previous,
                         "adjacent large buffers keep a run, a small buffer ends it");
            previous = batch.generation;
        }
        position += frames;
        time += frames * 1000000000ull / 48000;
        // The internal-only meter may receive an empty enabled-bus callback.
        // It must not publish a new reading with the old deflection.
        if (! large)
        {
            tap.push (pcm.data(), 0, 2, true, true, position, time);
            const auto after = tap.reading();
            require (before.generation == after.generation && before.wallNanos == after.wallNanos
                     && before.needles[0].value == after.needles[0].value, "flush does not restamp VU");
        }
    }
    tap.interrupt();
    require (! tap.reading().feeding, "bypass interrupts VU");
    tap.pushWithSlices (pcm.data(), 16384, 2, true, true, position, time, true, true,
                        [] (const LiveReading&) noexcept {}, &batch);
    require (batch.valid && batch.generation > previous, "bypass ends the previous 49-point run");
}
