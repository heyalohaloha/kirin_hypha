#pragma once
#include "../src/live_compare/W5LinearRangeProof.h"
#include "live_compare/ReaperFixture.h"

namespace w5_linear_range_test
{
using namespace reaper_fixture;
constexpr std::uint32_t channels = 2, hz = 48000, latency = 480;
constexpr std::int32_t size = 512;

inline BlockClock linearBlock (std::uint64_t index, bool pre)
{
    BlockClock b;
    const auto delta = static_cast<std::int64_t> (index) * size;
    b.clock = (pre ? 5000 : 9000) + delta;
    b.project = 197000 + (pre ? latency : 0) + delta;
    b.frames = size;
    b.clockBasis = static_cast<std::uint8_t> (ClockBasis::reaperProcessing);
    b.clockAuthority = static_cast<std::uint8_t> (ClockAuthority::certifiedProject);
    b.clockValid = b.projectValid = b.playing = true;
    b.maximumDelaySamples = latency;
    b.runtimeChainA = 31; b.runtimeChainB = 37;
    b.runtimeRevision = pre ? 3 : 7;
    b.w5Pdc = { 31, 37, pre ? 5u : 9u, 1, pre ? 2u : 4u, index + 3, latency, pre ? 13u : 19u };
    return b;
}

inline W5CallbackFacts stamped (const BlockClock& b, std::uint64_t id, std::uint64_t generation)
{
    hypha::HostProcessClock host;
    host.hasPosition = host.playing = true;
    host.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
    host.positionSamples = b.project;
    return makeW5LocalFacts (host, b, { true, b.project, 1 }, id, generation, 1);
}

inline KirinAcceptedWatchRange reservation (std::uint64_t callback, std::uint64_t ring)
{
    const auto samples = static_cast<std::uint64_t> (size) * channels;
    return { ring, (callback - 1) * samples, callback * samples, 1, callback };
}

struct Scenario
{
    RingHeader ring;
    W5LinearPreTracker coverage;
    W5Selection selected;
    W5CallbackFacts post, lastPre;
    W5AcceptedPart full;

    Scenario()
    {
        ring.timing.ownerA.store (17); ring.timing.ownerB.store (29);
        selected.binding = { { 1, 2 }, 3, { 17, 29 }, { 19, 23 }, 5, hz, channels, 0 };
        selected.ticket = std::uint64_t (1) << 32; selected.format = 1;
        TimingPublisher publisher;
        TimingObserver observer;
        for (std::uint64_t i = 0; i < 28; ++i)
        {
            const auto a = linearBlock (i, true), b = linearBlock (i, false);
            W5Published identity;
            publisher.observe (ring.timing, a, hz, &identity);
            TimingSnapshot pre;
            require (readTiming (ring.timing, pre), "linear fixture uses publisher's coherent PRE snapshot");
            lastPre = stamped (a, i + 1, pre.generation);
            lastPre.publisher = identity;
            const auto pcm = reservation (i + 1, 11);
            const auto part = w5AcceptedPart (lastPre, pcm, channels, 0, size);
            require (part.has_value(), "complete PRE synthetic reservation");
            coverage.accept (lastPre, pcm, *part);
            ring.w5LinearCoverage.store (coverage.coverage);
            ring.w5CurrentControl.store (a.w5Pdc.control);
            post = stamped (b, i + 1, 2);
            post.timing = observer.observe (pre, b, hz, ringCapacityFrames);
            post.peerSnapshot = pre;
            if (i == 5)
            {
                selected.binding.pre_floor = pre.sequence;
                selected.floorGeneration = pre.generation;
                selected.floorEnd = part->end;
            }
        }
        post.selection = selected;
        require (post.timing.valid && post.timing.kind == LoopEntryKind::linear,
                 "normal delay is real TimingObserver linear, not a relabelled LOOP");
        full = *w5AcceptedPart (post, reservation (post.callbackId, 12), channels, 0, size);
    }

    auto prove (const W5AcceptedPart& part)
    { return proveW5LinearPost (post, selected, part, ring); }
};

inline void w5_reaper_linear_unique_full_pre_range (Scenario& a)
{
    const auto result = a.prove (a.full);
    require (result.has_value(), "all PRE frames and current role stamps prove exact POST range");
    require (result->interval.start == a.post.peerSnapshot.block.clock - latency
        && result->interval.end > a.post.peerSnapshot.block.clock && result->pdc.pre.generation != result->pdc.post.generation,
        "current POST interval crosses two accepted PRE callbacks, with distinct local stamps");
    auto part = reservation (a.post.callbackId, 12);
    part.end_sample = part.first_sample + 360 * channels;
    const auto offset = w5AcceptedPart (a.post, part, channels, 64, 360);
    require (offset.has_value() && a.prove (*offset).has_value()
        && a.prove (*offset)->interval.start == result->interval.start + 64,
        "an actual partial reservation uses its real frame offset and length");
    auto failed = a.coverage.coverage;
    ++failed.accepted.start; ++failed.projectStart;
    a.ring.w5LinearCoverage.store (failed);
    auto edge = a.selected;
    edge.binding.pre_floor = a.post.peerSnapshot.sequence - 2;
    edge.floorEnd = result->interval.start + 1;
    require (!proveW5LinearPost (a.post, edge, a.full, a.ring), "one sample before selection floor is not admitted");
    auto onlyLatest = W5LinearPreTracker {};
    const auto lastPcm = reservation (a.lastPre.callbackId, 11);
    const auto tail = w5AcceptedPart (a.lastPre, lastPcm, channels, 0, size);
    onlyLatest.accept (a.lastPre, lastPcm, *tail);
    a.ring.w5LinearCoverage.store (onlyLatest.coverage);
    require (!a.prove (a.full), "coverage after a missing callback cannot fill its earlier PRE frames");
    a.ring.w5LinearCoverage.store ({});
    require (!a.prove (a.full), "a failed sideband reservation has no coverage to claim");
    a.ring.w5LinearCoverage.store (a.coverage.coverage);
}

inline void w5_reaper_linear_rejects_two_addresses (Scenario& a)
{
    auto& pre = a.post.peerSnapshot;
    auto anchor = pre.anchor;
    const auto end = pre.block.clock + pre.block.frames;
    const auto start = end - 10000, split = end - 4000, sameProject = a.post.local.project - 200;
    pre.anchor.runStart = start;
    pre.anchor.intervals = { start, sameProject, split, sameProject, end };
    require (!a.prove (a.full), "two full candidates are ambiguous even with valid linear K");
    pre.anchor = anchor;
}

inline void w5_reaper_linear_rejects_stale_generation (Scenario& a)
{
    auto old = a.coverage.coverage;
    --old.pdc.generation;
    a.ring.w5LinearCoverage.store (old);
    require (!a.prove (a.full), "same owner and delay cannot use an expired PRE stamp");
    a.ring.w5LinearCoverage.store (a.coverage.coverage);
    const auto control = a.ring.w5CurrentControl.exchange (0);
    require (!a.prove (a.full), "PRE control retirement precedes the next native callback");
    a.ring.w5CurrentControl.store (control);
    a.ring.timing.sequence.fetch_add (2);
    require (!a.prove (a.full), "a newer PRE callback cannot certify the older POST reservation");
}

inline void run()
{
    Scenario a;
    w5_reaper_linear_unique_full_pre_range (a);
    w5_reaper_linear_rejects_two_addresses (a);
    w5_reaper_linear_rejects_stale_generation (a);
}
}
