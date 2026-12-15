#include "u07q/Bridge.h"
using namespace hypha::u07q;

struct Input
{
    double value = 0;
    int getNumSamples() const { return 16; }
    int getNumChannels() const { return 2; }
    double getSample (int, int) const { return value; }
};

int main()
{
    const Format f { 1, 48000, 16, 2, 2, 64 };
    Tap a, b;
    a.pcm.resize (64);
    b.pcm.resize (64);
    if (! a.append (Input { 0.125 }, f, 4, false) || ! b.append (Input {}, f, 4, true)) return 1;
    if (a.pcm[31] != 0.125f || b.pcm[31] != 0 || b.committed.load() != 32) return 2;
    if (a.append (Input {}, f, 21, false) || b.append (Input { 0.1 }, f, 20, true)) return 3;
    if (b.append (Input {}, f, 36, true)) return 4;
    for (int i = 0; i < 1500; ++i) b.baseline (Input {}, f, i * 16, i + 1);
    if (! b.witnessed (1500, 48000) || b.witnessed (500001501, 48000)) return 5;
    b.baseline (Input { 1.0e-7 }, f, 24000, 1501);
    if (b.witnessed (1501, 48000)) return 6;
    // Isolated decision tests. These are already classified observations,
    // not audio capture, correlation, clock admission or permission to emit.
    using TapState = MarkerCheck::TapState;
    using Arrival = MarkerCheck::Arrival;
    using Result = MarkerCheck::Result;
    const MarkerCheck::Evidence mark { 73, 0, TapState::exact, TapState::exact, Arrival::unique, 0 };
    if (MarkerCheck::compare (mark, nullptr) != Result::consistent) return 7;
    auto next = mark;
    next.m = Arrival::noPeak;
    next.lag = UINT64_MAX;
    if (MarkerCheck::compare (next, nullptr) != Result::noPath) return 8;
    next.m = Arrival::missing;
    if (MarkerCheck::compare (next, nullptr) != Result::unknown) return 9;
    auto second = mark;
    second.stage = 1;
    next = second;
    next.m = Arrival::ambiguous;
    if (MarkerCheck::compare (next, &mark) != Result::unknown) return 10;
    next = second;
    ++next.lag;
    if (MarkerCheck::compare (next, &mark) != Result::unknown) return 11;
    if (MarkerCheck::compare (second, &mark) != Result::consistent) return 12;
    next = second;
    next.b = TapState::missing;
    if (MarkerCheck::compare (next, &mark) != Result::unknown) return 13;
    next.b = TapState::mismatch;
    if (MarkerCheck::compare (next, &mark) != Result::leak) return 14;
    next = second;
    next.a = TapState::mismatch;
    if (MarkerCheck::compare (next, &mark) != Result::leak) return 15;
    next = mark;
    next.lag = UINT64_MAX;
    if (MarkerCheck::compare (next, nullptr) != Result::unknown) return 16;
    if (MarkerCheck::compare (second, nullptr) != Result::unknown) return 17;
    next = second;
    ++next.plan;
    if (MarkerCheck::compare (next, &mark) != Result::unknown) return 18;
    ++second.stage;
    if (MarkerCheck::compare (second, &mark) != Result::unknown) return 19;
    // A negative observation is diagnostic only in an intact stage chain.
    auto missing = mark;
    missing.stage = 1;
    missing.m = Arrival::noPeak;
    missing.lag = UINT64_MAX;
    if (MarkerCheck::compare (missing, &mark) != Result::noPath) return 20;
    auto stale = mark;
    ++stale.plan;
    if (MarkerCheck::compare (missing, &stale) != Result::unknown) return 21;
    stale = mark;
    stale.b = TapState::missing;
    if (MarkerCheck::compare (missing, &stale) != Result::unknown) return 22;
    stale = mark;
    stale.m = Arrival::ambiguous;
    if (MarkerCheck::compare (missing, &stale) != Result::unknown) return 23;
    stale = mark;
    stale.lag = UINT64_MAX;
    if (MarkerCheck::compare (missing, &stale) != Result::unknown) return 24;
    next = missing;
    ++next.stage;
    if (MarkerCheck::compare (next, &mark) != Result::unknown) return 25;
    next = missing;
    next.lag = 0; // inconsistent: no peak but an actual lag attached
    if (MarkerCheck::compare (next, &mark) != Result::unknown) return 26;
    next = missing;
    next.a = TapState::missing;
    if (MarkerCheck::compare (next, &mark) != Result::unknown) return 27;
    next = missing;
    next.b = TapState::mismatch;
    if (MarkerCheck::compare (next, &stale) != Result::leak) return 28;
    auto last = mark;
    last.stage = 5;
    next = mark;
    next.stage = 6;
    if (MarkerCheck::compare (next, &last) != Result::consistent) return 29;
    last = next;
    ++next.stage;
    if (MarkerCheck::compare (next, &last) != Result::unknown) return 30;

    // Commit a real Tap prefix before sealing. No product audio or host involved.
   #if defined (__APPLE__) || defined (_WIN32)
    struct Block
    {
        int hot = -1;
        int getNumChannels() const { return 2; }
        int getNumSamples() const { return 480; }
        double getSample (int ch, int i) const { return 2*i+ch == hot ? 1.0e-7 : 0.; }
    };
    const Format shape { 11, 48000, 480, 2, 2, 64 };
    using Step = RelativeCycle::Step;
    auto exercise = [&] (Word origin, Word id, int hot, bool omitA, bool omitB) -> Word {
        RelativeCycle c;
        c.ticket = id;
        c.base = origin;
        c.project.store (240000);
        c.armed.store (true);
        Tap proofA, proofB;
        proofA.pcm.resize (960);
        proofB.pcm.resize (960);
        hypha::HostProcessClock state {};
        state.hasPosition = true;
        state.positionSamples = 240000;
        state.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
        state.auxiliary.source = hypha::AuxiliaryClockSource::vst3Continuous;
        const Word since = id * 1000000000ULL, muted = origin + 50 * shape.frames;
        // POST readback is an independent requirement: drain/current alone
        // cannot distinguish a missing publication from an empty queue.
        const receipts::Binding binding { 73, 73, 5, id, 73, 73 };
        receipts::Exchange exchange (123, binding);
        receipts::Cursor cursor;
        using Read = receipts::Cursor::Read;
        using Producer = receipts::Producer;
        if (! exchange.claim (Producer::pre, 1, 123, binding)
            || ! exchange.claim (Producer::post, 2, 123, binding)) return UINT64_MAX;
        Word released = 0;
        std::int64_t at = -1;
        for (unsigned n = 0; n <= 50; ++n)
        {
            Word tick = since + n * 10000000ULL;
            for (auto side : { pre, tapA, post, tapB })
            {
                state.callbackNanos = tick;
                if (c.advance (side, state, shape, tick, at, released, muted) != Step::valid
                    || Word (at) != origin + n * shape.frames || c.sealed.load()) return UINT64_MAX;
                if (n == 50)
                {
                    if (side == tapA && ! omitA && proofA.append (Block {}, shape, at, false))
                        c.aEnd.store (Word (at) + shape.frames);
                    if (side == post)
                    {
                        // Inject an already-classified event; no Rust call or PCM claim.
                        const receipts::Receipt proof { 73, 73, 5, id, 73, 73, tick, at,
                                                        shape.frames, 0, receipts::Event::postClearAndCaptured };
                        receipts::Receipt got;
                        if (exchange.publish (Producer::post, 3, proof)
                            || ! exchange.currentBinding (Producer::post, 2, binding)
                            || cursor.next (exchange, Producer::pre, 1, got) != Read::unavailable
                            || ! exchange.publish (Producer::post, 2, proof)
                            || cursor.next (exchange, Producer::pre, 1, got) != Read::observation
                            || ! binding.includes (got) || ! got.exact (Producer::post)
                            || got.tickNanos != tick || got.position != at || got.frames != shape.frames
                            || got.event != receipts::Event::postClearAndCaptured
                            || cursor.next (exchange, Producer::pre, 1, got) != Read::unavailable)
                            return UINT64_MAX;
                        released = tick;
                    }
                    if (side == tapB && ! omitB && proofB.append (Block { hot }, shape, at, true))
                        c.bEnd.store (Word (at) + shape.frames);
                }
                tick += 500;
            }
        }
        state.callbackNanos = since + 510000000;
        const auto result = c.advance (pre, state, shape, state.callbackNanos, at, released, muted);
        if (omitA || omitB || hot >= 0)
            return result == Step::invalid && ! c.sealed.load() ? 0 : UINT64_MAX;
        const auto end = c.sealed.load();
        if (result != Step::complete || end != origin + 51 * shape.frames
            || c.aEnd.load() != end || c.bEnd.load() != end) return UINT64_MAX;
        // Late A cannot move the sealed boundary. Controller-level invalidation is separate.
        state.callbackNanos += 500;
        auto late = shape;
        ++late.epoch;
        if (c.advance (tapA, state, late, state.callbackNanos, at, released, muted) != Step::complete
            || c.sealed.load() != end) return UINT64_MAX;
        return end;
    };
    Word origin = 0;
    MarkerCheck::Evidence previous {};
    for (unsigned s = 0; s != 7; ++s)
    {
        const Word id = 100 + s;
        const receipts::Binding binding { 73, 73, 5, id, 73, 73 };
        receipts::Receipt proof { 73, 73, 5, id, 73, 73, id * 1000000000ULL,
                                  static_cast<std::int64_t> (origin), 480, 480 };
        if (! proof.exact (receipts::Producer::pre) || ! binding.includes (proof)) return 31;
        auto staleProof = proof;
        --staleProof.epoch;
        if (binding.includes (staleProof)) return 32;
        staleProof = proof;
        --staleProof.run;
        if (binding.includes (staleProof)) return 33;
        staleProof = proof;
        ++staleProof.preparation;
        if (binding.includes (staleProof)) return 34;
        auto item = mark;
        item.stage = s;
        if (MarkerCheck::compare (item, s ? &previous : nullptr) != Result::consistent) return 35;
        previous = item;
        origin = exercise (origin, id, -1, false, false);
        if (origin != Word (s+1) * 51 * shape.frames) return 36;
    }
    if (exercise (0, 107, -1, true, false) || exercise (0, 108, -1, false, true)) return 37;
    for (int hot = 0; hot < 960; ++hot)
        if (exercise (0, Word (109+hot), hot, false, false)) return 38;
    // Format rejection happens before advance. Keep the last accepted
    // predecessor, the expected role and each participant's *own* epoch.
    Run invalid;
    invalid.relative.ticket = 101;
    invalid.relative.armed.store (true);
    invalid.expected[tapA] = shape;
    hypha::HostProcessClock state {};
    state.hasPosition = true;
    state.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
    state.callbackNanos = 100;
    std::int64_t position = -1;
    if (invalid.relative.advance (pre, state, shape, 100, position, 0, 0) != Step::valid) return 39;
    auto changed = shape;
    ++changed.epoch;
    invalid.callbackFailed (8, 120, tapA, changed, 2, FailureKind::epoch);
    invalid.callbackFailed (10, 130, tapB, shape, 2, FailureKind::tap);
    if (! invalid.failurePublished.load() || invalid.reason.load() != 8
        || invalid.interruptedAt.load() != 120) return 40;
    const auto& first = invalid.firstFailure;
    if (first.kind != FailureKind::epoch || first.actual != tapA || first.before.expected != tapA
        || first.before.last != 100 || first.before.sameRole || first.before.sameWorker != 1
        || first.observed.epoch != 12 || invalid.expected[tapA].epoch != 11) return 41;
    Run prepared;
    prepared.preparationChanged (tapB, 5, 6, 400);
    prepared.abort (1, 0);
    if (! prepared.failurePublished.load() || prepared.reason.load() != 8
        || prepared.interruptedAt.load() != 400 || prepared.firstFailure.actual != tapB
        || prepared.firstFailure.kind != FailureKind::preparation
        || prepared.firstFailure.pinnedRevision != 5 || prepared.firstFailure.seenRevision != 6
        || prepared.firstFailure.before.expected != count) return 42;
   #endif
    return 0;
}
