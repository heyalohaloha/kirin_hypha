#pragma once
#include "../src/live_compare/W5CallbackFacts.h"
#include "../src/HyphaW5LevelPresentation.h"
#include "live_compare/ReaperFixture.h"

namespace reaper_w5_coverage_test
{
using namespace reaper_fixture;

// A real TimingObserver reading from a synthetic REAPER loop. No invented K or
// reaperBound tags: the same processor proof gates the POST receipt.
inline void presentation()
{
    using hypha::observatory::W5LevelPresentation;
    W5LevelPresentation ui;
    KirinObservatoryFrame frame {};
    frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
    frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
    frame.meter.measurement_epoch = 1;
    frame.meter.generation = 2;
    frame.meter.observed_frames = 300;
    frame.comparison_identity = 4;
    frame.comparison_generation = 5;
    KirinW5LevelDelta delta {};
    delta.values[0] = -6.02; delta.values[1] = 100.0;
    delta.measurement_epoch = 1;
    delta.meter_generation = 2;
    delta.observed_frames = 300;
    delta.binding_revision = 9;
    delta.post_ticket = 2;
    delta.pre_generation = 3;
    delta.remaining_ms = 100;
    delta.mask = 1;
    require (ui.set (frame, &delta, 50.0), "new W5 LEVEL point is eligible for the real LEVEL painter");
    const auto* ready = ui.current (frame, 51.0);
    require (ready && std::abs (ui.choose (ready, 0, 0.0) + 6.02) < 0.001
        && std::isnan (ui.choose (ready, 1, 0.0)), "W5 preserves each slot, no short-term substitute");
    ui.set (frame, &delta, 100.0);
    require (!ui.current (frame, 150.0), "polling the original point cannot extend its display lifetime");
    frame.delta_available = 1;
    require (!ui.current (frame, 110.0) && std::abs (ui.choose (nullptr, 0, 10.0) - 10.0) < 0.001,
             "an active legacy value remains the source");
    frame.delta_available = 0;
    ++frame.comparison_generation;
    require (!ui.current (frame, 110.0), "a different frame comparison generation cannot display cached W5");
}

inline void check()
{
    presentation();
    Host host;
    host.length = 384000;
    host.runtimeBound = true;
    host.runtimeDelay = 480;
    auto& h = host.ring->header;
    W5PreContinuity writer;
    W5Selection selected;
    selected.binding.rate = rate;
    TimingSnapshot pre;
    for (std::uint64_t i = 0; i < 100; ++i)
    {
        host.consume();
        require (readTiming (h.timing, pre), "W5 reads a coherent PRE timing callback");
        W5CallbackFacts observed;
        observed.local = host.pre;
        observed.processingEnd = host.pre.clock + host.pre.frames;
        observed.span = { 1, pre.generation, 1, 1 };
        observed.publisher = { pre.ownerA, pre.ownerB, pre.generation, pre.sequence };
        constexpr auto fixtureFrames = static_cast<std::uint64_t> (frames);
        const auto last = (i + 1) * fixtureFrames;
        writer.observe (observed, { 1, last - fixtureFrames, last, 1, i + 1 });
        h.w5Coverage.store (writer.coverage);
        if (i == 60)
        {
            selected.binding.pre_owner[0] = pre.ownerA;
            selected.binding.pre_owner[1] = pre.ownerB;
            selected.binding.pre_floor = pre.sequence;
            selected.floorGeneration = pre.generation;
            selected.floorEnd = observed.processingEnd;
        }
    }
    W5CallbackFacts facts;
    facts.local = host.post;
    facts.timing = host.evidence;
    facts.peerSnapshot = pre;
    require (facts.timing.valid && facts.timing.kind == LoopEntryKind::reaperBound,
             "measured loop actually supplies a REAPER PDC proof");
    const auto proof = proveW5Post (facts, selected, h);
    require (proof.generation == pre.generation && proof.serial == pre.sequence
        && proof.start == host.post.clock - host.evidence.k && proof.end - proof.start == host.post.frames,
        "POST gets the complete same-generation accepted PRE address");
    auto rejected = facts;
    ++rejected.timing.k;
    require (!proveW5Post (rejected, selected, h).generation, "K alone cannot supply a different address");
    rejected = facts;
    rejected.local.runtimeExpired = true;
    require (!proveW5Post (rejected, selected, h).generation, "expired PDC cannot supply a W5 interval");
    rejected = facts;
    rejected.timing.kind = LoopEntryKind::linear;
    require (!proveW5Post (rejected, selected, h).generation, "legacy linear timing does not certify W5");
    rejected = facts;
    auto& two = rejected.peerSnapshot.anchor.intervals;
    two.start = proof.start - 2 * facts.local.frames;
    two.project = facts.local.project - facts.local.frames;
    two.split = proof.start;
    two.splitProject = facts.local.project;
    require (!proveW5Post (rejected, selected, h).generation, "two current PRE addresses never pick a lap");
    auto hole = writer.coverage;
    hole.start = proof.start + 1;
    h.w5Coverage.store (hole);
    require (!proveW5Post (facts, selected, h).generation, "one missing first PRE frame rejects the full POST block");
    h.w5Coverage.store (writer.coverage);
    h.timing.sequence.fetch_add (2);
    require (!proveW5Post (facts, selected, h).generation, "stale acceptance cannot certify a newer PRE callback");
}
}
