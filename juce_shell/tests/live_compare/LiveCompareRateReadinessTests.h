// Drive only processed audio frames: host speed and wall-clock scheduling do not set the deadline.
static void freshMatchesAtSupportedRates()
{
    bool allReady = true;
    for (const auto sampleRate : { 48000u, 96000u, 176400u, 192000u })
        for (const int blockFrames : { 512, 768 })
        {
            if (blockFrames == 768 && sampleRate != 192000u) continue;
            Pair pair (sampleRate, blockFrames);
            MatchResult result;
            while (pair.clock + blockFrames <= 4 * sampleRate)
            {
                pair.runBlocks (1, 1.0f, 0.5f);
                // Retry every half second of audio, as preparation does, once history can qualify.
                if (pair.clock >= 3 * sampleRate
                    && (pair.clock / (sampleRate / 2) != (pair.clock - blockFrames) / (sampleRate / 2)))
                {
                    result = computeMatch (*pair.ring, pair.renderer, sampleRate);
                    if (result.ok()) break;
                }
            }
            std::printf ("fresh MATCH rate=%u block=%d audio=%.6f failure=%d (%s)\n",
                         sampleRate, blockFrames, static_cast<double> (pair.clock) / sampleRate,
                         static_cast<int> (result.failure), result.failure == MatchFailure::overwritten
                             ? "overwritten" : result.ok() ? "ok" : "not ready");
            allReady = allReady && result.ok();
        }
    std::fflush (stdout);
    require (allReady, "fresh MATCH is ready within four seconds at every supported rate");
}
