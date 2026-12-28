#pragma once

#include "../../src/app_compare/WinAppPacketContinuity.h"

#include <cstdint>

namespace hypha::tests::ordinary_packet_window
{
using namespace hypha::app_compare;
using Ns = std::uint64_t;
using Result = WinAppPacketResult;
using End = WinAppPacketEnd;

constexpr Ns ms = 1'000'000, first = 4'000 * ms, second = first + 1'000 * ms;
constexpr Ns recent = first + 30 * ms; // only the oldest entry expires at 'second'

WinAppPacketDecision evaluate (WinAppPacketContinuity& stream, Ns now, bool gap, Ns age100ns = 0)
{
    const auto ticks = now / 100;
    return stream.evaluate (now, ticks - age100ns, ticks, true, false, gap);
}
bool acceptFresh (WinAppPacketContinuity& stream, Ns when)
{
    if (evaluate (stream, when, false).result != Result::accepted) return false;
    stream.noteAccepted (when);
    return true;
}
bool seed20 (WinAppPacketContinuity& stream, bool bothFlags = false)
{
    for (unsigned i = 0; i < 20; ++i)
    {
        const auto when = first + i * (recent - first);
        if (! acceptFresh (stream, when - 2) ||
            evaluate (stream, when, true, bothFlags ? 2'500'000 : 0).result != Result::dropped) return false;
    }
    return true;
}
template<class Check>
void verify (Check check)
{
    {
        WinAppPacketContinuity stream;
        check ("a 21st gap one nanosecond before the oldest expires ends this stream",
               seed20 (stream) && acceptFresh (stream, second - 2)
               && evaluate (stream, second - 1, true).end == End::unavailable);
    }
    {
        WinAppPacketContinuity stream;
        check ("the next isolated gap after rotating one oldest slot still sees the other 19 plus the new one",
               seed20 (stream) && acceptFresh (stream, second - 1)
               && evaluate (stream, second, true).result == Result::dropped
               && acceptFresh (stream, second + 1)
               && evaluate (stream, second + 2, true).end == End::unavailable);
    }
    {
        WinAppPacketContinuity stream;
        const auto after = first + 600 * ms;
        check ("at a full discontinuity count a merely late packet is dropped without consuming a gap",
               seed20 (stream) && acceptFresh (stream, after - 1)
               && evaluate (stream, after, false, 2'500'000).result == Result::dropped
               && acceptFresh (stream, after + 1)
               && evaluate (stream, after + 2, true).end == End::unavailable);
    }
    {
        WinAppPacketContinuity stream;
        check ("twenty late-and-discontinuous packets each charge one discontinuity, not two",
               seed20 (stream, true) && acceptFresh (stream, second - 2)
               && evaluate (stream, second - 1, true, 2'500'000).end == End::unavailable);
    }
    {
        WinAppPacketContinuity firstStream, separate;
        check ("an independent already-open PCM stream does not inherit the other's full window",
               seed20 (firstStream) && acceptFresh (firstStream, second - 2)
               && evaluate (firstStream, second - 1, true).end == End::unavailable
               && acceptFresh (separate, second - 2)
               && evaluate (separate, second - 1, true).result == Result::dropped);
    }
}
} // namespace hypha::tests::ordinary_packet_window
