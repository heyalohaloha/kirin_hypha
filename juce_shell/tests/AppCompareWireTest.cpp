#include "../src/HyphaAppCompareWire.h"

#include <array>
#include <iostream>
#include <string_view>

namespace wire = kirin::app_compare::wire;
namespace {
using Packet = std::array<std::uint8_t, wire::headerBytes + wire::maxBodyBytes + wire::extensionLimit>;
constexpr std::size_t n = wire::headerBytes + wire::audioHeaderBytes + 8;
constexpr std::size_t a = wire::headerBytes;
constexpr wire::Identity id{0x8877665544332211ull, 0xfedcba9876543210ull, 3, 8};

Packet packet() {
    Packet p{};
    if (!wire::writeEnvelope(p.data(), n, wire::Kind::audio, id, n - a)) return {};
    wire::store64(p.data() + a, 1);
    wire::store64(p.data() + a + 8, 42);
    wire::store64(p.data() + a + 16, 100500);
    wire::store32(p.data() + a + 24, 1);
    wire::store32(p.data() + a + 28, 48000);
    wire::store32(p.data() + a + 32, 8);
    wire::store32(p.data() + a + 36, 1);
    p[a+40] = static_cast<std::uint8_t>(wire::Layout::stereoLR);
    p[a+41] = wire::timestampValid;
    p[a+42] = wire::pcmFloat32;
    return p;
}

bool check(std::string_view test) {
    Packet p = packet();
    wire::Audio d;
    auto run = [&](std::size_t size = n) { return wire::decodeAudio(p.data(), size, d); };
    using E = wire::Error;
    if (run() != E::none || d.frames != 1 || d.firstFrame != 42 || d.pcm != p.data() + a + wire::audioHeaderBytes)
        return false;
    if (test == "version_boundary") return p[4] == 1 && p[5] == 0 && p[6] == 0 && p[7] == 0;
    if (test == "length_boundary") {
        constexpr std::size_t full = a + wire::maxBodyBytes;
        wire::store32(p.data() + 12, wire::maxBodyBytes);
        wire::store32(p.data() + a + 24, wire::maxFrames);
        wire::store32(p.data() + a + 32, wire::maxPcmBytes);
        return run(full) == E::none && d.pcmBytes == wire::maxPcmBytes && run(full + 1) == E::length;
    }
    if (test == "features_boundary") {
        wire::store16(p.data() + 8, a + 4);
        for (std::size_t i = n; i-- > a;) p[i+4] = p[i];
        wire::store16(p.data() + a, 0x8001);
        wire::store16(p.data() + a + 2, 0);
        return run(n + 4) == E::none;
    }
    if (test == "session_boundary") {
        if (d.identity.sessionLow != id.sessionLow || d.identity.sessionHigh != id.sessionHigh
            || p[24] != 0x11 || p[31] != 0x88) return false;
        wire::store64(p.data() + 24, 0); wire::store64(p.data() + 32, 0);
        return run() == E::requiredValue && d.pcm == nullptr;
    }
    if (test == "generation_boundary") {
        wire::store32(p.data() + 40, std::numeric_limits<std::uint32_t>::max());
        if (run() != E::none || d.identity.generation != std::numeric_limits<std::uint32_t>::max()) return false;
        wire::store32(p.data() + 40, 0); return run() == E::requiredValue;
    }
    if (test == "format_generation_boundary") {
        wire::store32(p.data() + 44, 0); return d.identity.formatGeneration == 8 && run() == E::requiredValue;
    }
    if (test == "sequence_boundary") {
        wire::store64(p.data() + a, std::numeric_limits<std::uint64_t>::max());
        if (run() != E::none || d.sequence != std::numeric_limits<std::uint64_t>::max()) return false;
        wire::store64(p.data() + a, 0); return run() == E::requiredValue;
    }
    if (test == "first_frame_boundary") {
        const auto limit = std::numeric_limits<std::uint64_t>::max();
        wire::store64(p.data() + a + 8, limit - 1);
        if (run() != E::none || d.firstFrame != limit - 1) return false;
        wire::store64(p.data() + a + 8, limit); return run() == E::requiredValue;
    }
    if (test == "frame_count_boundary") {
        wire::store32(p.data() + a + 24, 0);
        if (run() != E::requiredValue) return false;
        wire::store32(p.data() + a + 24, wire::maxFrames + 1);
        return run() == E::requiredValue;
    }
    if (test == "capture_time_boundary") {
        if (!d.captureTimeValid || d.captureNs != 100500 || d.clockDomain != 1) return false;
        p[a+41] = 0;
        if (run() != E::requiredValue) return false;
        wire::store64(p.data() + a + 16, 0); wire::store32(p.data() + a + 36, 0);
        return run() == E::none && !d.captureTimeValid;
    }
    if (test == "rate_boundary") {
        for (std::uint32_t rate : {44100u, 48000u, 96000u}) {
            wire::store32(p.data() + a + 28, rate);
            if (run() != E::none || d.rateHz != rate) return false;
        }
        wire::store32(p.data() + a + 28, 96001); return run() == E::requiredValue;
    }
    if (test == "layout_boundary") {
        p[a+40] = static_cast<std::uint8_t>(wire::Layout::mono);
        wire::store32(p.data() + 12, n - a - 4); wire::store32(p.data() + a + 32, 4);
        if (run(n - 4) != E::none || d.layout != wire::Layout::mono) return false;
        p[a+40] = 3; return run(n - 4) == E::requiredValue;
    }
    if (test == "pcm_length_boundary") {
        wire::store32(p.data() + a + 32, 7); return run() == E::length && d.pcm == nullptr;
    }
    if (test == "gap_boundary") {
        p[a+41] |= wire::gapPresent;
        if (run() != E::requiredValue) return false;
        wire::store32(p.data() + a + 44, 1);
        return run() == E::none && d.hasGap && d.lostFrames == 1;
    }
    if (test == "reject_version") { p[6] = 1; return run() == E::version; }
    if (test == "reject_features") { p[23] = 0x80; return run() == E::features; }
    if (test == "reject_length") return run(0) == E::length && run(n - 1) == E::length;
    if (test == "reject_required") {
        constexpr auto size = wire::headerBytes + wire::controlBytes;
        p = {};
        if (!wire::writeEnvelope(p.data(), size, wire::Kind::control, id, wire::controlBytes)) return false;
        p[a] = static_cast<std::uint8_t>(wire::ControlEvent::ack);
        p[a+1] = static_cast<std::uint8_t>(wire::State::stopped);
        p[a+3] = static_cast<std::uint8_t>(wire::Ack::aRestored);
        wire::Control c;
        if (wire::decodeControl(p.data(), size, c) != E::none || c.ack != wire::Ack::aRestored) return false;
        p[a+1] = 10;
        return wire::decodeControl(p.data(), size, c) == E::requiredValue;
    }
    return false;
}
} // namespace
int main(int argc, char* argv[]) {
    if (argc == 2 && check(argv[1])) return 0;
    std::cerr << "APP wire contract case failed: " << (argc == 2 ? argv[1] : "missing case") << '\n';
    return 1;
}
