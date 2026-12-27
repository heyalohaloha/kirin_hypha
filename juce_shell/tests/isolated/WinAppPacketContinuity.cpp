#include "../../src/app_compare/WinAppPacketContinuity.h"
#include "WinAppPacketContinuityWindow.h"
#include "../../src/HyphaAppCompareReceiver.h"
#include <iostream>

using namespace hypha::app_compare;
namespace app = kirin::app_compare;
namespace wire = app::wire;
using Result = WinAppPacketResult;
using End = WinAppPacketEnd;
static constexpr std::uint64_t ms = 1'000'000, start = 3'000 * ms;

static WinAppPacketDecision packet (WinAppPacketContinuity& c, std::uint64_t now,
                                    std::int64_t ageMs = 0, bool gap = false,
                                    bool complete = true, bool timestampError = false)
{
    const auto ticks = now / 100u;
    return c.evaluate (now, ticks - ageMs * 10'000, ticks, complete, timestampError, gap);
}

using Receiver = app::Receiver<4>;
static bool receiverTest (bool resume)
{
    Receiver r;
    const Receiver::Format f { {1, 2, 1, 1}, 48000, 1, wire::Layout::stereoLR, 200 * ms, resume };
    if (! r.armQuiescent (f)) return false;
    auto publish = [&] (std::uint64_t seq, std::uint64_t ts)
    {
        constexpr auto size = wire::headerBytes + wire::audioHeaderBytes + 8u;
        std::array<std::uint8_t, size> bytes {};
        if (! wire::writeEnvelope (bytes.data(), size, wire::Kind::audio, f.id, wire::audioHeaderBytes + 8u))
            return false;
        auto* a = bytes.data() + wire::headerBytes;
        wire::store64 (a, seq);
        wire::store64 (a + 8, seq - 1u);
        wire::store64 (a + 16, ts);
        wire::store32 (a + 24, 1);
        wire::store32 (a + 28, f.rateHz);
        wire::store32 (a + 32, 8);
        wire::store32 (a + 36, f.clockDomain);
        a[40] = static_cast<std::uint8_t> (f.layout);
        a[41] = wire::timestampValid;
        a[42] = wire::pcmFloat32;
        wire::store32 (a + wire::audioHeaderBytes, 0x3e800000u);
        return r.submit (bytes.data(), size, ts + 1);
    };
    Receiver::OutputBlock held {}, next {};
    if (! publish (1, start) || ! r.acquire (held, start + 2) || ! publish (2, start + 3)) return false;
    const auto retired = r.discardBufferedAfterSourceGap();
    if (! resume)
        return ! retired && r.acquire (next, start + 5)
            && r.authorizeTransientOutput (held, start + 5) && next.captureNs == start + 3;
    if (! retired || ! r.discardBufferedAfterSourceGap()
        || r.authorizeTransientOutput (held, start + 6)
        || r.acquire (next, start + 6)) return false; // drain/keep DAW
    if (! publish (3, start + 7) || ! r.acquire (next, start + 9)
        || next.captureNs != start + 7 || next.samples[0] != 0.25f) return false;
    r.invalidate (app::Invalid::disconnected);
    return ! r.discardBufferedAfterSourceGap() && ! r.acquire (next, start + 10);
}

int main()
{
    int good = 0, total = 0;
    auto check = [&] (const char* name, bool ok) {
        ++total; good += ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
    };
    auto seeded = [] { WinAppPacketContinuity c; c.noteAccepted (start); return c; };
    // Six synthetic scheduler/sleep gaps. A pending, timestamp-current packet
    // is accepted before the idle check; an empty event or rejected old packet
    // never renews the previous deadline. Native clock behavior is separate.
    bool gaps = true;
    for (const auto gap : {500ULL, 1100ULL, 3000ULL, 10000ULL, 60000ULL, 28800000ULL})
    {
        auto stream = seeded();
        const auto now = start + gap * ms;
        const auto lastMs = start / ms, nowMs = now / ms;
        gaps = gaps && winPacketIdleExpired(true,nowMs,lastMs)==(gap>3000ULL)
            && !winPacketIdleExpired(false,nowMs,lastMs);
        const auto fresh = packet(stream,now,0);
        gaps = gaps && fresh.result==Result::accepted;
        if (fresh.result==Result::accepted)
        {
            stream.noteAccepted(now);
            gaps = gaps && !winPacketIdleExpired(true,nowMs,nowMs);
        }
        auto old = seeded();
        const auto stale = packet(old,now,201);
        // Existing recovery safety remains intact; no unacceptable packet
        // is called fresh simply because an event was ready.
        gaps = gaps && stale.result!=Result::accepted;
        if (gap>800ULL) gaps = gaps && stale.end==End::timeout;
    }
    check ("six_gaps_ready_fresh_first_idle_silence_and_stale_gates", gaps);
    auto c = seeded();
    check ("late handoff does not renew recovery", packet (c,start+700*ms,199).result == Result::accepted
        && c.finishSubmission (start+702*ms,true) == Result::dropped
        && c.recoveryExpired (start+801*ms));
    c = seeded();
    check ("drop without earlier discontinuity starts recovery", c.finishSubmission(start+100*ms,true)==Result::dropped
        && !c.recoveryExpired(start+800*ms) && c.recoveryExpired(start+801*ms));
    c = seeded();
    check ("250ms_late_after_valid_dropped", packet (c, start + 250 * ms, 250).result == Result::dropped);
    check ("fresh_packet_resumes", packet (c, start + 251 * ms).result == Result::accepted);
    check ("drop_does_not_refresh_grace", ! c.recoveryExpired (start + 800 * ms)
           && c.recoveryExpired (start + 800 * ms + 1));
    check ("fresh_after_recovery_timeout_is_not_accepted", packet (c, start + 801 * ms).end == End::timeout);
    c = seeded();
    check ("200ms_on_boundary_accepted", packet (c, start + 250 * ms, 200).result == Result::accepted);
    check ("800ms_on_boundary_drops", packet (c, start + 800 * ms, 201).result == Result::dropped);
    check ("over_800ms_ends", packet (c, start + 801 * ms, 201).end == End::timeout);
    c = {};
    check ("initial_discontinuity_preserves_normal_first_packet", packet (c, start, 0, true).result == Result::accepted);
    check ("late_first_packet_ends", packet (c, start, 201).end == End::timeout);
    c = seeded();
    check ("later_discontinuity_drops", packet (c, start + ms, 0, true).result == Result::dropped);
    check ("after_a_glitch_fresh_pcm_resumes", packet (c, start + 2 * ms).result == Result::accepted);
    check ("future_timestamp_ends", packet (c, start + 2 * ms, -1).end == End::timeout);
    check ("timestamp_error_not_dropped", packet (c, start + 2 * ms, 0, true, true, true).end == End::unavailable);
    check ("missing_or_invalid_packet_not_dropped", packet (c, start + 2 * ms, 0, true, false).end == End::unavailable);
    check ("zero_qpc_rejected", c.evaluate (start, 0, start / 100, true, false, false).end == End::unavailable);
    check ("mapped_clock_underflow_rejected", c.evaluate (100, 8, 9, true, false, false).end == End::unavailable);
    c = seeded();
    bool first20 = true;
    for (unsigned i = 0; i < 20; ++i)
    {
        const auto now = start + (10 + i * 40) * ms;
        c.noteAccepted (now - 1);
        first20 = first20 && packet (c, now, 0, true).result == Result::dropped;
    }
    check ("up_to_20_discontinuities_in_rolling_second", first20);
    c.noteAccepted (start + 780 * ms);
    check ("21st_discontinuity_ends_even_with_fresh_packets_between", packet (c, start + 781 * ms, 0, true).end == End::unavailable);
    c.noteAccepted (start + 1'009 * ms);
    check ("glitch_exactly_one_second_old_not_counted", packet (c, start + 1'010 * ms, 0, true).result == Result::dropped);
    check ("buffer_drain_discards_old_pcm_without_rearming", receiverTest (true));
    check ("drain_not_enabled_for_other_format", receiverTest (false));
    hypha::tests::ordinary_packet_window::verify (check);
    std::cout << good << '/' << total << " PASS\n";
    return good == total ? 0 : 1;
}
