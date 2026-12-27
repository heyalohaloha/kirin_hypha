#include "../src/HyphaAppCompareReceiver.h"

#include <iostream>
#include <string_view>

namespace ab = kirin::app_compare;
namespace wire = ab::wire;
namespace {
using Receiver = ab::Receiver<2>;
constexpr wire::Identity session{27, 61, 5, 3};
using Packet = std::array<std::uint8_t, wire::headerBytes + wire::audioHeaderBytes + 8>;
constexpr auto audio = wire::headerBytes;

std::size_t make(Packet& p, std::uint64_t seq, const Receiver::Format& f, bool gap = false) {
    p = {};
    const auto samples = f.layout == wire::Layout::mono ? 1u : 2u;
    const auto n = audio + wire::audioHeaderBytes + samples * 4u;
    if (!wire::writeEnvelope(p.data(), n, wire::Kind::audio, f.id, static_cast<std::uint32_t>(n - audio))) return 0;
    auto* a = p.data() + audio;
    wire::store64(a, seq);
    wire::store64(a + 8, seq - 1);
    wire::store64(a + 16, 100);
    wire::store32(a + 24, 1);
    wire::store32(a + 28, f.rateHz);
    wire::store32(a + 32, samples * 4u);
    wire::store32(a + 36, f.clockDomain);
    a[40] = static_cast<std::uint8_t>(f.layout); a[41] = wire::timestampValid | (gap ? wire::gapPresent : 0);
    a[42] = wire::pcmFloat32;
    wire::store32(a + 44, gap ? 1 : 0);
    wire::store32(a + wire::audioHeaderBytes, 0x3e800000u);       // +0.25
    if (samples == 2) wire::store32(a + wire::audioHeaderBytes + 4, 0xbf000000u); // -0.5
    return n;
}

// Two 30-minute spans of detached, virtual audio time. This checks sequence,
// fixed storage reuse and absence of retired authorization, not CPU or RSS.
bool virtualHourReuse()
{
    constexpr std::uint32_t rate = 48000, frames = 1024;
    constexpr std::uint64_t halfHourFrames = 30ull * 60 * rate;
    static_assert(halfHourFrames % frames == 0);
    Receiver r;
    Receiver::Format f { session, rate, 4, wire::Layout::stereoLR, 200000000 };
    Receiver::OutputBlock last {};
    std::array<std::uint8_t, audio + wire::audioHeaderBytes + frames * 8> packet {};
    for (std::uint32_t span = 0; span < 2; ++span)
    {
        if (! r.armQuiescent(f)) return false;
        if (span && (r.authorizeOutput(last, last.captureNs + 4, true, true)
                     || r.invalidReason() != ab::Invalid::none)) return false;
        for (std::uint64_t offset = 0; offset < halfHourFrames; offset += frames)
        {
            const auto ts = 1'000'000ull + (halfHourFrames * span + offset) * 1'000'000'000ull / rate;
            if (! wire::writeEnvelope(packet.data(), packet.size(), wire::Kind::audio, f.id,
                                      wire::audioHeaderBytes + frames * 8)) return false;
            auto* a = packet.data() + audio;
            wire::store64(a, offset / frames + 1);
            wire::store64(a + 8, offset);
            wire::store64(a + 16, ts);
            wire::store32(a + 24, frames);
            wire::store32(a + 28, rate);
            wire::store32(a + 32, frames * 8);
            wire::store32(a + 36, f.clockDomain);
            a[40] = static_cast<std::uint8_t>(f.layout); a[41] = wire::timestampValid;
            a[42] = wire::pcmFloat32;
            wire::store32(a + wire::audioHeaderBytes, 0x3e800000u);
            if (! r.submit(packet.data(), packet.size(), ts + 1) || ! r.acquire(last, ts + 2)
                || ! r.authorizeOutput(last, ts + 3, true, true) || last.frames != frames
                || last.captureNs != ts || last.samples[0] != 0.25f) return false;
        }
        const auto then = last.captureNs;
        r.invalidate(ab::Invalid::disconnected);
        if (r.authorizeOutput(last, then + 4, true, true)) return false;
        ++f.id.generation;
    }
    return true;
}

bool check(std::string_view test) {
    if (test == "soak_virtual_hour_reuse") return virtualHourReuse();
    const bool mono = test.find("_mono") != std::string_view::npos;
    const std::uint32_t rate = test.find("441") != std::string_view::npos ? 44100
        : test.find("960") != std::string_view::npos ? 96000 : 48000;
    Receiver::Format f{session, rate, 4, mono ? wire::Layout::mono : wire::Layout::stereoLR, 20};
    Receiver r;
    Receiver::OutputBlock prior, next;
    Packet packet;
    if (!r.armQuiescent(f)) return false;
    auto push = [&](std::uint64_t seq, std::uint64_t now = 102, bool gap = false) {
        const auto size = make(packet, seq, f, gap);
        return r.submit(packet.data(), size, now);
    };
    if (!push(1) || !r.acquire(prior, 103) || !r.authorizeOutput(prior, 104, true, true)
        || prior.frames != 1 || prior.channels != (mono ? 1u : 2u)
        || prior.samples[0] != 0.25f || (!mono && prior.samples[1] != -0.5f)) return false;

    if (test.find("format_") == 0) return true;
    using I = ab::Invalid;
    auto stopped = [&](I why) {
        return r.invalidReason() == why && !r.acquire(next, 104)
            && !r.authorizeOutput(prior, 105, true, true) && !push(2);
    };
    if (test == "fail_full") {
        if (!(push(2) && push(3) && !push(4) && stopped(I::full))) return false;
        // Live capture alone can span a stopped host. A validated drop
        // is not a new arm and cannot forgive bad input while waiting for ACK.
        f.resumeAfterStall = true;
        auto backlog = [&] {
            ++f.id.generation;
            return r.armQuiescent(f) && push(1) && r.acquire(prior, 103)
                && push(2) && push(3) && push(4) && r.invalidReason() == I::none
                && !r.authorizeOutput(prior, 104, true, true);
        };
        if (!backlog() || !push(5) || r.acquire(next, 105) || next.frames || next.lease
            || r.acquire(next, 105) || !push(6) || !r.acquire(next, 106)
            || prior.lease == next.lease || r.authorizeOutput(prior, 106, true, true)
            || !r.authorizeOutput(next, 106, true, true)) return false;

        // Fresh input arrives after the queued head expired, before full.
        ++f.id.generation;
        if (!r.armQuiescent(f) || !push(1)) return false;
        const auto late = make(packet, 2, f);
        wire::store64(packet.data() + audio + 16, 121);
        if (!r.submit(packet.data(), late, 121) || r.acquire(next, 121)
            || r.invalidReason() != I::none) return false;
        const auto resume = make(packet, 3, f);
        wire::store64(packet.data() + audio + 16, 122);
        if (!r.submit(packet.data(), resume, 122) || !r.acquire(next, 122)
            || next.captureNs != 122) return false;

        if (!backlog() || push(6) || !stopped(I::sequence)) return false;
        if (!backlog() || push(5, 105, true) || !stopped(I::gap)) return false;
        // Late sound is never output, but a stalled sender does not end the
        // comparison: the next fresh block resumes under a new lease.
        const auto pushAt = [&](std::uint64_t sequence, std::uint64_t capture, std::uint64_t now) {
            const auto bytes = make(packet, sequence, f);
            wire::store64(packet.data() + audio + 16, capture);
            return r.submit(packet.data(), bytes, now);
        };
        if (!backlog() || !pushAt(5, 101, 122) || r.invalidReason() != I::none
            || r.acquire(next, 122) || !pushAt(6, 102, 123) || r.acquire(next, 123)
            || !pushAt(7, 123, 124) || !r.acquire(next, 124) || next.captureNs != 123
            || r.authorizeOutput(prior, 124, true, true)
            || !r.authorizeOutput(next, 124, true, true)) return false;
        // The consumer meets an expired queue first: all of it goes, not one block.
        ++f.id.generation;
        if (!r.armQuiescent(f) || !pushAt(1, 100, 100) || !pushAt(2, 101, 101)
            || r.acquire(next, 122) || r.invalidReason() != I::none
            || !pushAt(3, 122, 123) || !r.acquire(next, 123) || next.captureNs != 122) return false;
        // Nothing fresh for four age limits, a first late block, or a block from
        // the future still ends the source.
        ++f.id.generation;
        if (!r.armQuiescent(f) || !pushAt(1, 100, 100) || !pushAt(2, 110, 180)
            || pushAt(3, 111, 181) || !stopped(I::deadline)) return false;
        ++f.id.generation;
        if (!r.armQuiescent(f) || pushAt(1, 100, 121) || !stopped(I::deadline)) return false;
        ++f.id.generation; // also right after start, when "never fresh" is close to now
        if (!r.armQuiescent(f) || pushAt(1, 20, 50) || !stopped(I::deadline)) return false;
        // A consumer held up after reading its clock is not sound from the future.
        ++f.id.generation;
        if (!r.armQuiescent(f) || !pushAt(1, 130, 131) || r.lastSubmitWasLate() || r.acquire(next, 125)
            || r.invalidReason() != I::none || !r.acquire(next, 131) || next.captureNs != 130
            || !pushAt(2, 131, 152) || !r.lastSubmitWasLate()) return false;
        ++f.id.generation;
        if (!r.armQuiescent(f) || !pushAt(1, 100, 100) || pushAt(2, 130, 110)
            || !stopped(I::deadline)) return false;
        if (!backlog() || push(5, 99) || !stopped(I::deadline)) return false;
        if (!backlog()) return false;
        const auto size = make(packet, 5, f);
        wire::store32(packet.data() + audio + wire::audioHeaderBytes, 0x7fc00000u);
        if (r.submit(packet.data(), size, 105) || !stopped(I::stale)) return false;
        if (!backlog()) return false;
        r.invalidate(I::protectedAudio);
        if (!stopped(I::protectedAudio)) return false;
        if (!backlog()) return false;
        r.invalidate(I::disconnected);
        if (!stopped(I::disconnected)) return false;

        ++f.id.generation;
        if (!r.armQuiescent(f) || !push(1) || !r.acquire(next, 120)) return false;
        return !r.authorizeOutput(next, 121, true, true) && r.invalidReason() == I::none
            && pushAt(2, 121, 122) && r.acquire(next, 122) && r.authorizeOutput(next, 122, true, true);
    }
    if (test == "fail_sequence") {
        if (push(1) || !stopped(I::sequence)) return false; // duplicate
        ++f.id.generation;
        if (!r.armQuiescent(f) || !push(1) || !push(2) || !r.acquire(prior, 104)) return false;
        return !push(1) && stopped(I::sequence);           // reverse
    }
    if (test == "fail_stale") {
        auto wrong = f;
        wrong.id.generation++;
        const auto size = make(packet, 2, wrong);
        return !r.submit(packet.data(), size, 103) && stopped(I::stale);
    }
    if (test == "fail_gap") return !push(2, 103, true) && stopped(I::gap);
    if (test == "fail_deadline") return push(2) && !r.acquire(next, 121) && stopped(I::deadline);
    if (test == "fail_disconnected") { r.invalidate(I::disconnected); return stopped(I::disconnected); }
    if (test == "fail_protected") { r.invalidate(I::protectedAudio); return stopped(I::protectedAudio); }
    if (test == "generation_before_read") {
        if (!push(2)) return false;
        r.invalidate(I::stale);
        return !r.acquire(next, 104) && next.frames == 0 && next.lease == 0;
    }
    if (test == "generation_after_read") {
        if (!push(2) || !r.acquire(next, 104)) return false;
        r.invalidate(I::stale);
        return !r.authorizeOutput(next, 105, true, true);
    }
    if (test == "generation_before_output") {
        auto freshFormat = f;
        freshFormat.id.generation++;
        if (!r.armQuiescent(freshFormat)
            || r.authorizeOutput(prior, 99999, true, true)
            || r.invalidReason() != I::none) return false;
        const auto size = make(packet, 1, freshFormat);
        return r.submit(packet.data(), size, 103) && r.acquire(next, 104)
            && !r.authorizeOutput(next, 105, false, true)
            && !r.authorizeOutput(next, 105, true, false)
            && r.authorizeOutput(next, 105, true, true);
    }
    return false;
}
}
int main(int argc, char* argv[]) {
    if (argc == 2 && check(argv[1])) return 0;
    std::cerr << "APP receiver case failed: " << (argc == 2 ? argv[1] : "missing case") << '\n';
    return 1;
}
