#pragma once
#include "AaxChunkChain.h"

#include <cmath>
#include <limits>

// INV-LC22 in the same shape. PRE reports its wraps; POST's are measured from the first one.
static void aaxChunkFollowsTheHostsLoop()
{
    using namespace aax_chunk_test;
    Options options;
    options.k = 512; options.loopFrames = 48000;
    Chain chain (options);
    const auto chunksPerLap = 47;
    chain.run (chunksPerLap * 4);
    std::printf ("loop: K %lld, accepted %d, audible %d, first chunk %d, dropouts %d\n",
                 static_cast<long long> (chain.decision.k), chain.accepted, chain.proven, chain.firstAcceptChunk, chain.dropouts);
    require (chain.decision.kValid && chain.decision.k == 512, "the bounded proof holds with a split POST");
    require (chain.wrongAddress == 0 && chain.wrongPcm == 0, "every accepted loop block is the PRE at clock minus K");
    require (chain.accepted > 0 && chain.dropouts == 0, "a measured wrap keeps the proof");
    require (chain.firstAcceptChunk >= 43 + 8, "no PRE before both sides measured the cycle, then eight host reports");

    // POST's first wrap measures the cycle; then eight host reports, whatever the buffer. At 64
    // frames sixteen named callbacks per chunk would otherwise finish the count at once.
    Options fine = options;
    fine.postFrames = 64;
    Chain small (fine);
    small.run (chunksPerLap * 4);
    require (small.decision.kValid && small.wrongPcm == 0 && small.firstAcceptChunk >= 43 + 8,
             "named callbacks never count towards the initial loop proof");

    // A step that is not the loop's wrap is a seek, whatever the position.
    chain.chunk ([] (int i, BlockClock& b) { if (i == 0) { b.project += 2400; b.loop.ppq += 0.1; } });
    require (! chain.decision.kValid && chain.report.verdict != Verdict::accepted, "a seek inside a loop drops K");

    // A contradictory or missing PPQ inside a proven chunk: POST at once, and fresh proof returns.
    for (const auto ppq : { 0.25, std::numeric_limits<double>::quiet_NaN() })
    {
        Chain contradicted (options);
        contradicted.run (chunksPerLap * 3);
        require (contradicted.decision.kValid && contradicted.proven > 0, "the fixture sounds PRE in the loop");
        const auto before = contradicted.dropouts;
        contradicted.chunk ([ppq] (int i, BlockClock& b) { if (i == 2) b.loop.ppq = std::isnan (ppq) ? ppq : b.loop.ppq + ppq; });
        require (contradicted.dropouts > before && ! contradicted.decision.kValid, "no PRE on a contradicted position");
        contradicted.run (chunksPerLap * 3);
        require (contradicted.decision.kValid && contradicted.decision.k == 512 && contradicted.wrongPcm == 0
                 && contradicted.wrongAddress == 0, "the same K returns on new proof");
    }

    // Into a loop with K already proven: PRE keeps sounding until the callbacks past the first
    // wrap POST cannot name. The next report measures the cycle, so only a moment is POST.
    {
        Options linear;
        linear.k = 512;
        Chain entering (linear);
        entering.run (30);
        require (entering.decision.kValid && entering.decision.k == 512, "the fixture proves K in linear playback");
        const auto proven = entering.proven;
        entering.enterLoop (48000);
        entering.run (10);
        require (entering.proven > proven && entering.decision.kValid && entering.dropouts == 0, "a known K carries into the loop");
        entering.run (9);
        require (! entering.decision.kValid && entering.report.verdict != Verdict::accepted, "the first wrap withholds PRE");
        entering.run (10);
        require (entering.decision.kValid && entering.decision.k == 512 && entering.report.verdict == Verdict::accepted,
                 "the same K returns on the measured cycle, without another lap");
        const auto waited = entering.dropouts;
        require (waited <= 10 * 4, "only a moment around the wrap is POST");
        entering.run (chunksPerLap * 3);
        require (entering.dropouts == waited && entering.wrongAddress == 0 && entering.wrongPcm == 0, "later wraps keep PRE on");
    }
    // The same entry with K below zero: PRE's lead bounds it, so it proves itself the same way.
    {
        Options linear;
        linear.k = -512;
        Chain entering (linear);
        entering.run (30);
        require (entering.decision.kValid && entering.decision.k == -512, "the fixture proves a negative K");
        entering.enterLoop (48000);
        entering.run (10);
        require (entering.decision.kValid && entering.dropouts == 0, "a known negative K carries into the loop");
        entering.run (chunksPerLap * 4);
        require (entering.decision.kValid && entering.decision.k == -512, "a negative K holds through the wraps");
        require (entering.dropouts <= 12 * 4 && entering.wrongAddress == 0 && entering.wrongPcm == 0,
                 "at most a moment around the first wrap is POST");
        const auto audible = entering.proven;
        entering.leaveLoop();
        entering.run (30);
        require (entering.decision.kValid && entering.decision.k == -512 && entering.proven > audible
                 && entering.wrongPcm == 0, "linear playback keeps it");
        Chain moved (linear);
        moved.run (30);
        moved.enterLoop (48000);
        moved.run (chunksPerLap * 2);
        moved.setK (512);
        moved.run (chunksPerLap * 3);
        require (moved.decision.kValid && moved.decision.k == 512 && moved.wrongAddress == 0 && moved.wrongPcm == 0,
                 "a delay that makes K positive proves it inside the loop");
    }

    // From the start of a loop as well, once both sides measured the cycle.
    Options past;
    past.k = -512; past.loopFrames = 48000;
    Chain ahead (past);
    ahead.run (chunksPerLap * 4);
    require (ahead.decision.kValid && ahead.decision.k == -512 && ahead.accepted > 0
             && ahead.wrongAddress == 0 && ahead.wrongPcm == 0, "a negative K proves itself inside a loop");
    auto compact = past; compact.loopFrames = 17000;
    Chain shortUnique (compact);
    shortUnique.run (160);
    require (shortUnique.decision.kValid && shortUnique.decision.k == -512 && shortUnique.accepted > 0
             && shortUnique.wrongAddress == 0 && shortUnique.wrongPcm == 0,
             "a shorter loop still plays the unique written negative candidate");
    // A range that is no whole number of samples, as most tempos make it: whether the host's laps differ by one
    // sample or are rounded, both signs of K are proven and no lap interrupts PRE.
    for (const int postFrames : { 1024, 256, 64 })
        for (const int preFrames : { 1024, 256 })
            for (const double length : { 23414.634, 44307.692 })
                for (const int laps : { 0, 1, 2 })
                    for (const std::int64_t k : { 512, -512, 4096, -900, 0 })
                    {
                        Options tempo;
                        tempo.postFrames = postFrames; tempo.preFrames = preFrames; tempo.k = k;
                        tempo.loopMusical = length; tempo.loopExact = laps == 0;
                        tempo.loopFrames = static_cast<std::int64_t> (laps == 2 ? std::ceil (length) : std::floor (length));
                        Chain fractional (tempo);
                        const int chunks = static_cast<int> (length / 1024) + 1;
                        fractional.run (chunks * 4);
                        const auto before = fractional.accepted;
                        fractional.run (chunks * 20);
                        require (fractional.decision.kValid && fractional.decision.k == k && fractional.wrongAddress == 0
                                 && fractional.wrongPcm == 0, "a range of any tempo proves the same K");
                        require (fractional.accepted - before == chunks * 20 * (1024 / postFrames), "no lap of it interrupts PRE");
                    }
    // Counted from the second lap, where the laps still look alike, and with one side reporting every callback: the
    // first lap of the other length reaches POST before PRE has measured it, and is no reason to stop.
    for (const int postFrames : { 1024, 256, 64 })
        for (const int preFrames : { 1024, 256, 64 })
            for (const int linear : { 0, 1, 2 })
                for (const double length : { 23414.634, 44307.692 })
                    for (const std::int64_t k : { 512, -512, -900 })
                    {
                        Options tempo;
                        tempo.postFrames = postFrames; tempo.preFrames = preFrames; tempo.k = k;
                        tempo.postLinear = linear == 1; tempo.preLinear = linear == 2;
                        tempo.loopMusical = length; tempo.loopExact = true; tempo.loopFrames = static_cast<std::int64_t> (length);
                        Chain differing (tempo);
                        const int chunks = static_cast<int> (length / 1024) + 1;
                        differing.run (chunks * 2 + 3);
                        const auto before = differing.accepted;
                        differing.run (chunks * 5);
                        require (differing.wrongPcm == 0 && differing.wrongAddress == 0 && differing.decision.k == k
                                 && differing.accepted - before == chunks * 5 * (1024 / postFrames),
                                 "the first lap of another length does not interrupt PRE");
                    }
    // Reports before and past the first 8192 samples of the range, and a delay that changes around a wrap: the right
    // distance is never dropped, a changed one is out for no longer than PRE's one buffer until its next report.
    for (const int postFrames : { 1024, 64 })
        for (const int linear : { 0, 1, 2 })
            for (const double length : { 23414.634, 32768.0 })
                for (const std::int64_t k : { 512, -900 })
                    for (const std::int64_t from : { 0, 4096, 9001, 20480 })
                    {
                        Options tempo;
                        tempo.postFrames = postFrames; tempo.preFrames = 256; tempo.k = k;
                        tempo.postLinear = linear == 1; tempo.preLinear = linear == 2;
                        tempo.loopFrames = static_cast<std::int64_t> (length);
                        if (length < 32768.0) { tempo.loopMusical = length; tempo.loopExact = true; }
                        const int chunks = static_cast<int> (length / 1024) + 1;
                        Chain kept (tempo);
                        kept.relocate (from);
                        kept.run (chunks * 4);
                        const auto before = kept.accepted;
                        kept.run (chunks * 6);
                        require (kept.wrongAddress == 0 && kept.decision.k == k
                                 && kept.accepted - before == chunks * 6 * (1024 / postFrames), "a named place past a wrap keeps K");
                        for (int at = chunks - 2; at <= chunks + 1; ++at)
                        {
                            Chain moved (tempo);
                            moved.relocate (from);
                            moved.run (chunks * 3 + at);
                            require (moved.decision.kValid && moved.wrongAddress == 0, "K is proven before the delay moves");
                            moved.setK (k + 1);
                            moved.run (3);
                            const auto wrong = moved.wrongAddress;
                            require (wrong * postFrames <= 1024, "one changed sample lasts until PRE's next report at the most");
                            moved.run (chunks * 4);
                            require (moved.wrongAddress == wrong && moved.decision.kValid && moved.decision.k == k + 1,
                                     "the changed delay is measured again");
                        }
                    }
    // The change falls on a place named past a wrap and POST's next report is the start of the range itself.
    {
        Options met;
        met.postFrames = 1024; met.preFrames = 256; met.k = -513; met.loopFrames = 32768;
        Chain start (met);
        start.relocate (3704);
        start.run (119);
        require (start.decision.kValid && start.decision.k == -513 && start.wrongAddress == 0, "K is proven before the start is met");
        start.setK (-512);
        start.run (3);
        const auto wrong = start.wrongAddress;
        start.run (160);
        require (wrong <= 1 && start.wrongAddress == wrong && start.decision.k == -512, "the start does not excuse a doubt twice");
    }
    // The delay changes by one sample while POST never sees a PRE place the host itself named.
    for (const int laps : { 0, 1, 2 })
        for (const std::int64_t changed : { 511, 513, 700 })
        {
            Options tempo;
            tempo.postFrames = 1024; tempo.preFrames = 256; tempo.k = 512;
            tempo.loopMusical = laps == 2 ? 48000.0 : 44307.692; tempo.loopExact = laps == 0;
            tempo.loopFrames = static_cast<std::int64_t> (tempo.loopMusical);
            Chain chain (tempo);
            chain.run (180);
            require (chain.decision.kValid && chain.decision.k == 512 && chain.wrongPcm == 0, "the first delay is proven");
            chain.setK (changed);
            chain.run (4);
            const auto wrong = chain.wrongAddress;
            // At most the one chunk whose place is named past a wrap, until the host's next report.
            require (wrong <= (std::abs (changed - 512) == 1 ? 1 : 0), "one sample is not taken for the rounding of a lap");
            chain.run (200);
            const auto before = chain.accepted;
            chain.run (100);
            require (chain.wrongAddress == wrong && chain.decision.kValid && chain.decision.k == changed
                     && chain.accepted - before == 100, "the new delay is proven while the cycle plays");
        }
    // Further below zero than PRE has written, nothing can be read: no proof and no PRE.
    Options unwritten = past;
    unwritten.k = -4096;
    Chain beyond (unwritten);
    beyond.run (chunksPerLap * 4);
    require (beyond.accepted == 0, "a K past PRE's write end stays on POST in a loop");
}
