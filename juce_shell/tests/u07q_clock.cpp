#include "u07q/Clock.h"
#include "u07q/Bridge.h"
#include "u07q/Authority.h"
#include <string>
using namespace hypha;
using namespace hypha::u07q;
int main()
{
    Format f { 2, 48000, 256, 2, 2, 64 }, copy;
    HostProcessClock clock;
    clock.hasPosition = true;
    if (nativeClock (clock, f)) return 1;
    clock.auxiliary = { 100, AuxiliaryClockSource::audioUnitRender, true };
    if (nativeClock (clock, f)) return 2;
    clock.auxiliary.source = AuxiliaryClockSource::vst3Continuous;
    PairedClock pair;
    if (! pair.observe (false, clock, f) || ! pair.observe (true, clock, f)) return 3;
    clock.auxiliary.samples += 256;
    if (! pair.observe (false, clock, f)) return 4;
    ++clock.auxiliary.samples;
    if (pair.observe (true, clock, f) || ! pair.fault.load()) return 5;
    --clock.auxiliary.samples;
    if (pair.observe (true, clock, f)) return 6;
    Passive passive;
    Word render = 0;
    passive.publish (f, 100, clock, 0);
    if (! passive.read (copy, 101, render) || render != 356 || ! f.same (copy)
        || copy.epoch != 2 || passive.read (copy, 500000101, render)) return 7;
    // A block that lands after the reader took now is fresh, not "future".
    const char* why = "unset";
    if (! passive.read (copy, 99, render, nullptr, &why) || why != nullptr) return 35;
    if (passive.read (copy, 500000101, render, nullptr, &why)
        || std::string (why) != "older than 0.5 s") return 36;
    Passive silent;
    if (silent.read (copy, 101, render, nullptr, &why) || std::string (why) != "never processed") return 37;
    clock.auxiliary.samples = INT64_MAX;
    if (nativeClock (clock, f)) return 8;
    // REAPERD: no reader during a burst. Verify the surviving suffix,
    // exact overrun count and cumulative frames including the missing records.
    ClockRing<4> ring;
    ClockRing<4>::Row r {};
    if (ring.take (r)) return 9;
    clock.playing = true;
    for (Word i = 0; i < 10; ++i)
    {
        clock.positionSamples = 4096 + static_cast<std::int64_t> (i * 256);
        ring.publish (f, clock, 100 + i, true, 1000 + i, 88 + i);
    }
    for (Word i = 6; i < 10; ++i)
    {
        if (! ring.take (r) || r.number != i + 1 || r.gap != (i == 6 ? 6 : 0)
            || r.dropped != 6 || r.local != i * 256 || r.length != 256
            || r.worker != 88 + i || r.callback != 100 + i || r.host != 1000 + i || ! r.hasHost
            || r.project != 4096 + static_cast<std::int64_t> (i * 256)
            || ! r.hasPosition || ! r.playing || r.rate != 48000 || r.epoch != 2) return 10;
    }
    if (ring.take (r)) return 11;
    clock.hasPosition = false;
    clock.playing = false;
    f.frames = 128;
    f.epoch = 3;
    for (Word i = 0; i < 5; ++i) ring.publish (f, clock, 200 + i, false, 999);
    if (! ring.take (r) || r.gap != 1 || r.dropped != 7 || r.number != 12
        || r.local != 2688 || r.length != 128 || r.epoch != 3 || r.hasPosition
        || r.project != 0 || r.playing || r.hasHost || r.host != 0) return 12;
    // Catch up during live overwrite. Previously consumed rows do not count as lost.
    for (Word i = 0; i < 4; ++i) ring.publish (f, clock, 300 + i, false, 0);
    if (! ring.take (r) || r.number != 16 || r.gap != 3 || r.dropped != 10) return 13;
    // A ticket is an observation, never a replacement for a render clock.
    std::array<StopProbe, 4> probes {};
    const StoppedOrder::Chain chain { &probes[0], &probes[1], &probes[2], &probes[3] };
    const Format base { 11, 48000, 480, 2, 2, 64 };
    const Word start = 1000000000;
    HostProcessClock stopped {};
    stopped.hasPosition = true;
    stopped.positionSamples = 240000;
    stopped.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
    stopped.auxiliary.source = AuxiliaryClockSource::vst3Continuous;
    StoppedOrder::RelativeSpan span;
    auto check = [&] (unsigned defect) {
        const auto ticket = 100u + defect;
        for (unsigned k = 0; k < probes.size(); ++k)
        {
            probes[k].release();
            auto shape = base;
            shape.epoch += k; // independent, fixed preparation generations
            probes[k].open (ticket, k, shape, start);
        }
        for (unsigned n = 0; n < 52; ++n)
            for (unsigned k = 0; k < probes.size(); ++k)
            {
                auto shape = probes[k].pinned;
                auto observation = stopped;
                Word worker = 73;
                Word tick = start + 1 + n * 10000000 + k * 500;
                if (defect == 1 && k == 2) worker = 74;
                if (defect == 2 && k == 1) tick += 600;
                if (defect == 3 && k == 1 && n == 27)
                    probes[k].publish (shape, tick-1, worker, observation, 0);
                if (defect == 4 && k == 3 && n == 51) continue;
                if (defect == 5 && k == 2) observation.positionSamples += 256;
                if (defect == 6 && k == 0) observation.positionSamples -= 256;
                if (defect == 7 && k == 3 && n == 5) shape.frames = 224;
                if (defect == 8 && k == 0 && n == 12) ++shape.epoch;
                if (defect == 9 && k == 1 && n == 43) observation.playing = true;
                if (defect == 10 && k == 0 && n == 51) observation.hasPosition = false;
                if (defect == 11 && k == 2 && n == 29) worker = 0;
                if (defect == 12 && n == 35) observation.auxiliary.valid = true;
                if (defect == 13 && n >= 20) continue;
                if (defect == 14 && k == 3 && n == 17) worker = 8;
                if (defect == 18) worker = 73 + n % 3; // REAPER moves the chain between callbacks
                if (defect == 19 && k == 0 && n == 40) worker = 75; // one role alone moved
                probes[k].publish (shape, tick, worker, observation, 0);
            }
        for (auto& p : probes) p.close();
        if (defect == 15) probes[2].release();
        if (defect == 16) ++probes[1].rows[18].local;
        if (defect == 17) probes[3].writing.store (true);
        const auto* why = StoppedOrder::check (chain, ticket, start + 520000000, &span);
        probes[3].writing.store (false);
        return why;
    };
    if (check (0) != nullptr) return 14;
    // Even an exact order has no independent origin, route, or peak proof.
    PairedClock unresolved;
    if (nativeClock (stopped, base) || unresolved.observe (false, stopped, base)
        || ! unresolved.fault.load()) return 15;
    for (unsigned defect = 1; defect <= 17; ++defect)
        if (! check (defect)) return static_cast<int> (15 + defect);
    if (check (18) != nullptr) return 33;
    // A worker may move between quartets. Only 51 of 52 intervals closed.
    Word first = 0, limit = 0;
    if (span.ticket != 118 || span.closed != 51 || span.end != 51 * 480
        || ! span.interval (118, 0, first, limit) || first != 0 || limit != 480
        || ! span.interval (118, 50, first, limit) || first != 50 * 480 || limit != span.end)
        return 38;
    if (span.interval (118, 51, first, limit) || first || limit
        || span.interval (100, 0, first, limit)) return 39;
    if (! check (19)) return 34;
    if (span.ticket || span.end || span.closed || span.interval (118, 0, first, limit)) return 40;
    // A transient fault during Prepare must survive later healthy callbacks.
   #if defined (__APPLE__) || defined (_WIN32)
    std::array<Passive, 4> inputs {};
    StoppedOrder::Chain passiveChain {};
    Word serial = 200;
    auto sample = [&] (unsigned role, unsigned at, Word code) {
        ++serial;
        for (unsigned k = 0; k < inputs.size(); ++k)
        {
            auto& probe = inputs[k].study;
            probe.release();
            probe.open (serial, k, base, start);
            passiveChain[k] = &probe;
        }
        for (unsigned n = 0; n < 52; ++n)
            for (unsigned k = 0; k < inputs.size(); ++k)
                inputs[k].publish (base, start + 1 + n * 10000000 + k * 500, stopped,
                                   k == role && n == at ? code : 0);
        for (auto& p : inputs) p.study.close();
        return StoppedOrder::check (passiveChain, serial, start + 520000000, &span);
    };
    for (unsigned role = 0; role < 4; ++role)
        for (unsigned at : { 0u, 25u, 51u })
            for (Word code = 11; code <= 16; ++code)
            {
                if (! sample (role, at, code) || span.ticket || span.closed || span.end) return 41;
                if (sample (role, at, 0) || span.ticket != serial || span.closed != 51) return 42;
            }
   #endif

    // Exercise RelativeCycle itself, not just StoppedOrder::RelativeSpan.
   #if defined (__APPLE__) || defined (_WIN32)
    using Step = RelativeCycle::Step;
    auto cycle = [&] (unsigned defect, Word period) {
        RelativeCycle c;
        c.ticket = 901;
        c.armed.store (true);
        std::int64_t at = -1;
        const Side roles[] { pre, tapA, post, tapB, pre };
        for (unsigned i = 0; i != 5; ++i)
        {
            auto state = stopped;
            auto fmt = base;
            auto role = roles[i];
            const Word tick = start + (i == 4 ? period : 125000000ULL * i);
            state.callbackNanos = tick;
            if (i == 4)
            {
                if (defect == 1) state.playing = true;
                if (defect == 2) ++state.positionSamples;
                if (defect == 3) state.auxiliary.valid = true;
                if (defect == 4) fmt.wrapper = 3;
                if (defect == 5) role = tapA;
                if (defect == 6) state.hasPosition = false;
                if (defect == 7) ++state.callbackNanos;
            }
            const auto step = c.advance (role, state, fmt, tick, at, 0, 0);
            if (i != 4 && step != Step::valid) return false;
            if (i == 4 && (defect || period >= 500000000))
                return step == Step::invalid && ! c.sealed.load();
            if (step != Step::valid || at != (i == 4 ? 480 : 0)) return false;
        }
        return c.closed.load() == 480 && ! c.sealed.load();
    };
    for (unsigned defect = 1; defect <= 7; ++defect)
        if (! cycle (defect, 499999999)) return 43;
    if (! cycle (0, 499999999)) return 44;
    // Red on the current proposal: same-role gap = 500 ms, adjacent gaps = 125 ms.
    if (! cycle (0, 500000000)) return 45;

    // Each role must meet the original StopProbe gap bound. The preceding
    // roles in lap two still have 499999999 ns gaps. No other guard can
    // explain a rejection on the target role.
    auto gapAt = [&] (unsigned target, Word period) {
        RelativeCycle c;
        c.ticket = 902;
        c.armed.store (true);
        std::int64_t at = -1;
        const Side roles[] { pre, tapA, post, tapB };
        for (unsigned i = 0; i <= 4 + target; ++i)
        {
            auto state = stopped;
            const auto offset = i < 4 ? 0ULL : i == 4 + target ? period : 499999999ULL;
            const Word tick = start + (i % 4) * 125000000ULL + offset;
            state.callbackNanos = tick;
            const auto actual = c.advance (roles[i % 4], state, base, tick, at, 0, 0);
            const auto expected = i == 4 + target && period >= 500000000
                ? Step::invalid : Step::valid;
            if (actual != expected || c.sealed.load()) return false;
        }
        return true;
    };
    for (unsigned k = 0; k < 4; ++k)
        for (Word period : { 499999999ULL, 500000000ULL, 500000001ULL })
            if (! gapAt (k, period)) return 46 + static_cast<int> (k);
    // Adjacent-role order is strict but a positive 1ns gap is legal.
    for (const Word dt : { 0ULL, 1ULL, 500000000ULL })
    {
        RelativeCycle c;
        c.ticket = 903;
        c.armed.store (true);
        auto state = stopped;
        std::int64_t at = -1;
        state.callbackNanos = start;
        if (c.advance (pre, state, base, start, at, 0, 0) != Step::valid) return 50;
        state.callbackNanos += dt;
        const auto expected = dt == 1 ? Step::valid : Step::invalid;
        if (c.advance (tapA, state, base, start + dt, at, 0, 0) != expected) return 51;
    }

    // Call the proposed Authority::observe on stamps actually published by advance.
    // Every rejection poisons its own fresh run; no recovery by editing that run.
    auto consume = [&] (bool isPost, unsigned fault) {
        auto run = std::make_shared<Run>();
        run->binding = { 701, 701, 32, 904, 701, 701 };
        auto& c = run->relative;
        c.ticket = fault == 4 ? 903 : 904;
        c.armed.store (true);
        const std::atomic<bool> recording { false }, transport { true };
        Authority auth (fault == 1 ? ! isPost : isPost, 701, fault == 2 ? 700 : 701, base, run, recording, transport);
        const Side roles[] { pre, tapA, post, tapB };
        auto state = stopped;
        std::int64_t position = -1;
        const Side side = isPost ? post : pre;
        for (unsigned lap = 0; lap <= 50; ++lap)
            for (unsigned k = 0; k != 4; ++k)
            {
                state.callbackNanos = start + lap * 10000000ULL + k * 500;
                if (c.advance (roles[k], state, base, state.callbackNanos, position, 0, 0)
                    != Step::valid) return false;
                if (lap == 50 && roles[k] == side) break;
            }
        const auto tick = state.callbackNanos;
        if (! c.qualified.load() || position != 24000 || c.stamps[side].tick.load() != tick) return false;
        if (fault == 3) ++state.callbackNanos;
        Authority::Facts out {};
        out.position = -1;
        const auto ok = auth.observe (isPost, state, out);
        if (fault) return ! ok && run->failed.load() && c.stamps[side].tick.load() == tick
                      && out.position == -1 && ! out.source;
        if (! ok || run->failed.load() || c.stamps[side].tick.load() || out.position != 24000
            || out.source != KIRIN_HYPHA_CLOCK_STOPPED_PAIR || out.clockId != 701 || out.epoch != 701)
            return false;
        out = {};
        out.position = -1;
        return ! auth.observe (isPost, state, out) && run->failed.load()
            && out.position == -1 && ! out.source;
    };
    for (bool isPost : { false, true })
        for (unsigned fault = 0; fault <= 4; ++fault)
            if (! consume (isPost, fault)) return 52 + (isPost ? 5 : 0) + static_cast<int> (fault);

    // The diagnostic must describe the same losing callback, not a later
    // cancellation, silence check or rejection in an unrelated participant.
    auto diagnose = [&] (FailureKind expected, Word delta) {
        Run run;
        run.expected[pre] = base;
        run.relative.ticket = 13;
        run.relative.armed.store (true);
        auto& cycleUnderTest = run.relative;
        std::int64_t position = -1;
        auto state = stopped;
        Word tick = start;
        for (auto side : { pre, tapA, post, tapB })
        {
            state.callbackNanos = tick;
            if (cycleUnderTest.advance (side, state, base, tick, position, 0, 0) != Step::valid)
                return false;
            tick += 125000000;
        }
        const auto role = expected == FailureKind::order ? tapA : pre;
        tick = start + delta;
        state.callbackNanos = tick;
        if (expected == FailureKind::timestamp) ++state.callbackNanos;
        if (expected == FailureKind::project) ++state.positionSamples;
        if (expected == FailureKind::auxiliary) state.auxiliary.valid = true;
        if (expected == FailureKind::playing) state.playing = true;
        if (expected == FailureKind::overlap) cycleUnderTest.writing.test_and_set();
        Failure diagnostic;
        const auto result = cycleUnderTest.advance (role, state, base, tick, position, 0, 0, &diagnostic);
        if (expected == FailureKind::overlap) cycleUnderTest.writing.clear();
        if (result != Step::invalid || diagnostic.kind != expected) return false;
        run.callbackFailed (8, tick, role, base, 2, diagnostic.kind, &diagnostic.before);
        run.abort (2, tick + 1);
        run.preparationChanged (tapB, 3, 4, tick + 2);
        if (! run.failurePublished.load() || ! run.failed.load()) return false;
        const auto& first = run.firstFailure;
        const auto& before = first.before;
        return run.reason.load() == 8 && run.interruptedAt.load() == tick
            && first.kind == expected && first.actual == role && before.expected == pre
            && before.last == start + 375000000 && before.sameWorker == 1
            && before.sameRole == start + (role == tapA ? 125000000 : 0)
            && first.observed.same (base) && first.observed.epoch == base.epoch;
    };
    if (! diagnose (FailureKind::roleGap, 500000000)
        || ! diagnose (FailureKind::adjacentGap, 875000000)
        || ! diagnose (FailureKind::notIncreasing, 375000000)
        || ! diagnose (FailureKind::notIncreasing, 374999999)) return 62;
    for (const auto kind : { FailureKind::timestamp, FailureKind::project, FailureKind::auxiliary,
                             FailureKind::playing, FailureKind::order, FailureKind::overlap })
        if (! diagnose (kind, 499999999)) return 63;

    // Change actual execution thread *within* the quartet, not between PREs.
    RelativeCycle shifted;
    shifted.armed.store (true);
    auto state = stopped;
    state.callbackNanos = start;
    std::int64_t at = -1;
    if (shifted.advance (pre, state, base, start, at, 0, 0) != Step::valid) return 64;
    Failure workerDetail;
    Step outcome = Step::valid;
    std::thread other ([&] {
        state.callbackNanos = start + 1;
        outcome = shifted.advance (tapA, state, base, start + 1, at, 0, 0, &workerDetail);
    });
    other.join();
    if (outcome != Step::invalid || workerDetail.kind != FailureKind::worker
        || workerDetail.before.sameWorker != 0 || workerDetail.before.expected != tapA
        || workerDetail.before.last != start || workerDetail.before.sameRole != 0) return 65;
    // Release-only clock: a new frozen REAPER position is allowed after
    // interruption, but neither one role nor old evidence can authorize it.
    const auto recover = [&] (unsigned defect) {
        Run run;
        run.relative.ticket = run.binding.run = 27;
        run.binding.plan = run.binding.epoch = 1;
        run.relative.qualified.store (true);
        if (defect == 0)
            run.callbackFailed (14, start, pre, base, 2, FailureKind::host);
        else if (defect == 1 || defect == 10)
        {
            Previous before;
            before.expected = defect == 1 ? post : pre;
            run.callbackFailed (8, start, tapB, base, 2, FailureKind::order, &before);
        }
        else run.callbackFailed (defect % 2 ? 11 : 12, start, post, base, 2, FailureKind::host);
        if (defect == 10) return ! run.needsInterruptedTail();
        if (! run.needsInterruptedTail() || run.reason.load() == 0) return false;
        auto& tail = run.interruptedTail;
        tail.preStopped.store (defect != 2);
        tail.pairLost.store (defect == 3);
        auto observation = stopped;
        observation.positionSamples += 4096; // do not reuse the aborted project position
        std::int64_t found = -1;
        Word lastPost = 0;
        const std::array<Side, count> order { pre, tapA, post, tapB };
        for (unsigned n = 0; n <= 52; ++n)
            for (unsigned k = 0; k < order.size(); ++k)
            {
                const auto side = order[k];
                const auto tick = start + 1 + n * 10000000 + k * 500;
                observation.callbackNanos = tick;
                if (defect == 4 && side == tapA) continue;
                if (defect == 5 && n == 31) ++observation.positionSamples;
                if (defect == 6 && side == post) observation.playing = true;
                tail.observe (side, observation, base, tick, defect != 7);
                observation.playing = false;
                if (side == post)
                {
                    if (n < 50 && tail.take (tick, found)) return false;
                    lastPost = tick;
                }
            }
        if (defect == 8) tail.invalidate(); // lost format observed after last good stamp
        if (defect == 9) ++lastPost; // a different callback cannot borrow a stamp
        if (defect <= 1 || defect == 11 || defect == 12)
            return tail.ready (lastPost) && tail.take (lastPost, found)
                && found == 52 * 480 && ! tail.take (lastPost, found)
                && ! tail.ready (lastPost + InterruptedTail::freshness);
        return ! tail.take (lastPost, found);
    };
    for (unsigned defect = 0; defect <= 12; ++defect)
        if (! recover (defect)) return 66 + static_cast<int> (defect);

    // A live generic revoke takes the release-only path; neither a
    // never-started prepare nor an arbitrary order fault gains that path.
    Run interrupted;
    interrupted.relative.ticket = interrupted.binding.run = 29;
    interrupted.abort();
    if (interrupted.needsInterruptedTail()) return 79;
    interrupted.capture.store (true);
    if (! interrupted.needsInterruptedTail() || interrupted.reason.load() != 1) return 80;
    Format original512 = base;
    original512.frames = 512;
    Format changed256 = original512;
    ++changed256.epoch;
    changed256.frames = 256;
    Format returned512 = original512;
    returned512.epoch += 2;
    if (! InterruptedTail::sameGeometry (returned512, original512, 512, 512)
        || InterruptedTail::sameGeometry (returned512, original512, 256, 512)
        || InterruptedTail::sameGeometry (returned512, original512, 0, 512)) return 81;
    if (InterruptedTail::sameGeometry (changed256, original512, 256, 512)
        || InterruptedTail::sameGeometry (changed256, original512, 512, 512)) return 82;
    Format restored = base;
    restored.epoch += 2;
    auto& tail = interrupted.interruptedTail;
    tail.preStopped.store (true);
    auto observation = stopped;
    auto ticks = start;
    const std::array<Side, count> order { pre, tapA, post, tapB };
    const auto tailCycle = [&] (Format preFormat)
    {
        Word postTime = 0;
        for (unsigned k = 0; k < order.size(); ++k)
        {
            const auto role = order[k];
            observation.callbackNanos = ticks + 500 * k;
            tail.observe (role, observation, role == pre ? preFormat : restored,
                          observation.callbackNanos, true);
            if (role == post) postTime = observation.callbackNanos;
        }
        ticks += 10000000;
        return postTime;
    };
    Word t = 0;
    for (unsigned n = 0; n < 52; ++n) t = tailCycle (restored);
    std::int64_t found = 0;
    if (! tail.take (t, found) || tail.canPass (t) || ! tail.request (t)) return 83;
    t = tailCycle (restored);
    if (! tail.take (t, found) || ! tail.canPass (t)) return 84;
    Format changed = restored;
    ++changed.epoch;
    t = tailCycle (changed);
    if (tail.ready (t) || tail.canPass (t)) return 85;
    for (unsigned n = 0; n < 52; ++n) t = tailCycle (changed);
    if (! tail.take (t, found) || tail.canPass (t) || ! tail.request (t)) return 86;
    interrupted.abort (3);
    t = tailCycle (changed);
    if (tail.take (t, found) || tail.canPass (t) || tail.request (t)
        || interrupted.reason.load() != 1 || ! tail.pairLost.load()) return 87;
   #endif
    return 0;
}
