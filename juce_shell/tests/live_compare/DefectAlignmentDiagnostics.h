#pragma once

#include "AaxChunkChain.h"
#include "../../src/live_compare/LiveCompareOffset.h"
#include "../../src/live_compare/LiveComparePreAlign.h"

#include <cstdio>
#include <cstdlib>

namespace hypha::tests::defect_alignment_diagnostics
{
constexpr int rate = 48000;
constexpr int engineChunk = aax_chunk_test::chunkFrames;
constexpr std::int64_t delay215 = rate * 215 / 100;

inline double seconds (int chunks) noexcept
{
    return static_cast<double> (chunks * engineChunk) / rate;
}

// An actual Ring/renderer, wide candidate and strong fine windows; no host, UI, or elapsed wall clock.
// PreAlignState is the existing non-RT owner gate, not a substitute for the full message-thread cadence.
template <typename Require>
void stagedContentDelay (std::int64_t delayFrames, Require require)
{
    using namespace live_compare;
    aax_chunk_test::Options options;
    options.k = 512;
    options.postCarriesPre = true;
    options.verifyAlign = true;
    options.contentK = options.k + delayFrames; // POST lags PRE beyond the reported clock.
    aax_chunk_test::Chain chain (options);
    OffsetMonitor monitor;
    PreAlignState owner;
    int proposed = 0, firstStrong = 0, confirmed = 0, owned = 0, keptLive = 0;
    OffsetWindow previous {};
    std::int64_t center = 0;
    for (int chunks = 1; chunks <= 408 && owned == 0; ++chunks)
    {
        chain.chunk();
        // Serial service sampling, not a performance benchmark or a change to product cadence.
        if (chunks % 8 != 0) continue;
        if (center == 0)
        {
            const auto wide = searchWideOffset (chain.sharedRing(), chain.postRenderer());
            if (! wide.found || std::llabs (wide.lagFrames + delayFrames) > 32) continue;
            center = wide.lagFrames;
            proposed = chunks;
        }
        // As the product's service does: the mapping is read before the window, never after it.
        const auto mapping = chain.postRenderer().alignRevision();
        auto fine = measureOffset (chain.sharedRing(), chain.postRenderer(), center);
        fine.alignRevision = mapping;
        if (! fine.windowReady || fine.window == previous) continue;
        previous = fine.window;
        const bool correct = offsetCanVote (fine) && fine.lagFrames == -delayFrames && ! fine.verifySamples;
        const auto step = monitor.observe (fine, false);
        if (correct && firstStrong == 0) firstStrong = chunks;
        if (! step.settled) continue;
        require (correct && step.lagFrames == -delayFrames && firstStrong < chunks,
                 "A1: only two distinct strong windows at the exact displacement confirm");
        confirmed = chunks;
        PreAlignInput input;
        input.event = PreAlignEvent::estimate;
        input.active = true;
        input.context = fine.alignContext;
        input.revision = chain.postRenderer().alignRevision();
        input.k = chain.postRenderer().alignClockK();
        input.measuredRevision = fine.alignRevision;
        input.measuredK = fine.clockK;
        input.value = alignValue (step.lagFrames);
        auto stale = input;
        ++stale.revision;
        require (! owner.transition (stale).request && owner.keptValue().frames == 0,
                 "A1: stale permission cannot publish the right estimate");
        auto wrongClock = input;
        ++wrongClock.measuredK;
        require (! owner.transition (wrongClock).request && owner.keptValue().frames == 0,
                 "A1: current generation alone cannot publish a measurement from a different K");
        const auto accepted = owner.transition (input);
        std::printf ("A1 owner: request=%d frames=%lld kept=%lld revision=%llu/%llu/%llu k=%lld/%lld kept=%lld chain=%lld\n",
            accepted.request ? 1 : 0, static_cast<long long> (accepted.value.frames), static_cast<long long> (owner.keptValue().frames),
            static_cast<unsigned long long> (accepted.revision), static_cast<unsigned long long> (input.measuredRevision),
            static_cast<unsigned long long> (input.revision), static_cast<long long> (input.measuredK), static_cast<long long> (input.k),
            static_cast<long long> (owner.keptK()), static_cast<long long> (options.k));
        require (accepted.request && accepted.value.frames == delayFrames && owner.keptValue().frames == delayFrames
                 && accepted.revision == input.revision && owner.keptK() == options.k,
                 "A1: the current revision and K accept the already-proven amount");
        owned = chunks;
        chain.confirmAlign (accepted.value);
        for (int i = 1; i <= 12 && keptLive == 0; ++i)
        {
            chain.chunk();
            if (chain.report.stableSource && chain.report.preAudible
                && chain.postRenderer().alignFrames (alignOwner ({}, chain.sharedRing())) == delayFrames)
                keptLive = chunks + i;
        }
    }
    std::printf ("A1 %.2f s/48k: wide=%d (%.3fs) first-strong=%d (%.3fs) two-window=%d (%.3fs) owner=%d (%.3fs) stable-read=%d (%.3fs)\n",
        static_cast<double> (delayFrames) / rate, proposed, seconds (proposed), firstStrong, seconds (firstStrong), confirmed, seconds (confirmed),
        owned, seconds (owned), keptLive, seconds (keptLive));
    require (proposed > 0 && firstStrong >= proposed && confirmed > firstStrong && owned >= confirmed,
             "A1: discovery, first window, two-window confirmation and ownership are separate observations");
    require (keptLive > owned && chain.wrongAddress == 0 && chain.wrongPcm == 0,
             "A1: stable playback uses the proven samples, not just a published amount");
}

// Coarse repeated project positions, with exact/absent underlying timing authority. This is a
// deterministic boundary fixture, not a WaveOut simulation, real FX reproduction, or latency tuning.
template <typename Require>
void coarseCallbackMatrix (Require require)
{
    using namespace live_compare;
    constexpr std::int64_t delay = 1024;
    for (const int frames : { 512, 1024 })
    for (const int evidence : { 0, 1, 2 }) // proven; no usable clock; clock but unrelated PCM
    {
        aax_chunk_test::Options options;
        options.postFrames = frames;
        options.postCarriesPre = evidence != 2;
        options.contentK = options.k + delay;
        aax_chunk_test::Chain chain (options);
        for (int chunks = 0; chunks < 192; ++chunks)
            chain.chunk ([&] (int, BlockClock& b)
            {
                if (evidence == 1)
                {
                    b.projectValid = false;
                    b.clockValid = false;
                }
            });
        const auto first = measureOffset (chain.sharedRing(), chain.postRenderer());
        for (int chunks = 0; chunks < 6; ++chunks)
            chain.chunk ([&] (int, BlockClock& b)
            {
                if (evidence == 1) { b.projectValid = false; b.clockValid = false; }
            });
        const auto second = measureOffset (chain.sharedRing(), chain.postRenderer());
        OffsetMonitor monitor;
        const auto a = monitor.observe (first, false);
        const auto b = monitor.observe (second, false);
        require (! a.settled, "W4: one reported estimate cannot settle");
        require (evidence == 0
                   ? (first.windowReady && second.windowReady && !(first.window == second.window)
                      && b.settled && b.lagFrames == -delay)
                   : ! b.settled,
                 "W4: supported block size alone is not timing/content proof");
        PreAlignState notice;
        PreAlignInput in;
        in.active = true;
        in.event = b.settled ? PreAlignEvent::measured : PreAlignEvent::tick;
        in.pending = ! b.settled;
        in.spent = ! b.settled; // explicit elapsed budget control, not a measured wait
        const auto request = notice.transition (in);
        require (notice.notice (false).unmeasured == ! b.settled && request.value.frames == 0,
                 "W4: absent proof after the controlled budget says unmeasured, not a fabricated delay");
        if (! b.settled)
        {
            in.event = PreAlignEvent::measured; in.pending = false; in.spent = false;
            notice.transition (in);
            require (! notice.notice (false).unmeasured, "W4: later positive evidence clears the old notice");
        }
        std::printf ("W4 48k block=%d evidence=%d horizon=%.3fs accepted=%d windows=%d/%d strong=%d/%d settled=%d\n",
            frames, evidence, seconds (198), chain.accepted, first.windowReady, second.windowReady,
            offsetCanVote (first), offsetCanVote (second), b.settled);
    }
}
}
