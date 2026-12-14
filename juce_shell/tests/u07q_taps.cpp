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
    return 0;
}
