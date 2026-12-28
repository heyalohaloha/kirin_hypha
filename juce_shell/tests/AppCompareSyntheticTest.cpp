#include "../src/HyphaAppCompareMonitorGate.h"

#include <array>
#include <cstdio>
#include <iostream>
#include <string_view>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace ab = kirin::app_compare;
namespace wire = ab::wire;
namespace {
constexpr wire::Identity programId{21, 34, 1, 1}, externalId{55, 89, 2, 1};
constexpr std::size_t frames = 4, size = wire::headerBytes + wire::audioHeaderBytes + frames * 4;
using Packet = std::array<std::uint8_t, size>;
using Receiver = ab::Receiver<2>;
constexpr std::array<float, frames> program{-0.75f, 0.0f, 0.5f, 0.0f};
constexpr std::array<float, frames> external{0.0f, 0.25f, 0.0f, -0.25f};

bool binaryPipe(bool output) {
#ifdef _WIN32
    return _setmode(_fileno(output ? stdout : stdin), _O_BINARY) != -1;
#else
    (void) output;
    return true;
#endif
}
Packet synth(const wire::Identity& id, bool e) {
    Packet p{};
    const auto a = p.data() + wire::headerBytes;
    (void) wire::writeEnvelope(p.data(), size, wire::Kind::audio, id, size - wire::headerBytes);
    wire::store64(a, 1);
    wire::store64(a + 16, 100);
    wire::store32(a + 24, frames);
    wire::store32(a + 28, 48000);
    wire::store32(a + 32, frames * 4);
    wire::store32(a + 36, 1);
    a[40] = static_cast<std::uint8_t>(wire::Layout::mono);
    a[41] = wire::timestampValid; a[42] = wire::pcmFloat32;
    const auto& samples = e ? external : program;
    for (std::size_t i = 0; i < frames; ++i) {
        std::uint32_t bits;
        std::memcpy(&bits, &samples[i], sizeof(bits));
        wire::store32(a + wire::audioHeaderBytes + i * 4, bits);
    }
    return p;
}
bool emit() {
    if (!binaryPipe(true)) return false;
    const auto a = synth(programId, false);
    const auto e = synth(externalId, true);
    return std::fwrite(a.data(), 1, a.size(), stdout) == a.size()
        && std::fwrite(e.data(), 1, e.size(), stdout) == e.size() && std::fflush(stdout) == 0;
}

std::array<std::uint8_t, wire::headerBytes + wire::controlBytes> stateFrame(wire::State state) {
    std::array<std::uint8_t, wire::headerBytes + wire::controlBytes> p{};
    (void) wire::writeEnvelope(p.data(), p.size(), wire::Kind::control, externalId, wire::controlBytes);
    const auto a = wire::headerBytes;
    p[a] = static_cast<std::uint8_t>(wire::ControlEvent::state);
    p[a+1] = static_cast<std::uint8_t>(state);
    return p;
}

bool same(const float* x, const std::array<float, frames>& y) {
    if (!x) return false;
    for (std::size_t i = 0; i < y.size(); ++i) if (x[i] != y[i]) return false;
    return true;
}

bool consume(std::string_view which) {
    if (!binaryPipe(false)) return false;
    Packet aPacket{}, ePacket{};
    if (std::fread(aPacket.data(), 1, size, stdin) != size
        || std::fread(ePacket.data(), 1, size, stdin) != size || std::fgetc(stdin) != EOF
        || std::ferror(stdin)) return false;
    wire::Audio decodedA;
    if (wire::decodeAudio(aPacket.data(), size, decodedA) != wire::Error::none
        || decodedA.identity.sessionLow != programId.sessionLow) return false;
    std::array<float, frames> a{};
    for (std::size_t i = 0; i < frames; ++i) {
        const auto bits = wire::load32(decodedA.pcm + i * 4);
        std::memcpy(&a[i], &bits, sizeof(bits));
    }
    Receiver input;
    Receiver::OutputBlock block;
    if (!same(a.data(), program) || !input.armQuiescent({externalId, 48000, 1, wire::Layout::mono, 20})
        || !input.submit(ePacket.data(), size, 103) || !input.acquire(block, 104)
        || !same(block.samples.data(), external)) return false;
    using D = ab::Destination;
    using S = wire::State;
    auto choose = [&](D dest, S state, bool explicitE = true, bool proven = true) {
        const auto p = stateFrame(state);
        wire::Control control;
        if (wire::decodeControl(p.data(), p.size(), control) != wire::Error::none) return static_cast<const float*>(nullptr);
        return ab::chooseMonitorSource(input, block, {a.data(), frames, 1}, dest, control.state, 105, explicitE, proven);
    };
    // A valid E with a different pulse must first be positive. Silence or an
    // always-A implementation cannot pass the exclusion trials.
    if (!same(choose(D::monitor, S::audioValid), external)) return false;
    constexpr std::array<std::string_view, 10> labels{
        "idle", "permission", "denied", "no_playback", "valid", "protected", "interrupted",
        "stopped", "unsupported", "unknown_route"
    };
    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (which == labels[i]) {
            const auto state = static_cast<S>(i);
            if (!same(choose(D::monitor, state), state == S::audioValid ? external : program)) return false;
            const auto p = stateFrame(state);
            wire::Control c;
            if (wire::decodeControl(p.data(), p.size(), c) != wire::Error::none) return false;
            const bool terminal = state == S::protectedAudio || state == S::permissionDeniedOrRevoked
                || state == S::interrupted || state == S::stopped || state == S::unsupported
                || state == S::unknownRoute;
            if (input.handleControl(c) == terminal) return false;
            return same(choose(D::monitor, S::idle), program)
                && (!terminal || same(choose(D::monitor, S::audioValid), program));
        }
    }
    if (which == "exclude_a_only") return !same(choose(D::monitor, S::audioValid, false), external)
        && same(choose(D::monitor, S::audioValid, false), program)
        && same(choose(D::monitor, S::audioValid, true, false), program)
        && same(choose(D::monitor, S::audioValid), program);
    if (which == "exclude_after_stop") {
        input.invalidate(ab::Invalid::disconnected);
        return same(choose(D::monitor, S::stopped), program)
            && same(choose(D::monitor, S::audioValid), program)
            && !input.submit(ePacket.data(), size, 106);
    }
    auto exclude = [&](D dest) {
        return !same(choose(dest, S::audioValid), external) && same(choose(dest, S::audioValid), program);
    };
    if (which == "exclude_record") return exclude(D::recording);
    if (which == "exclude_realtime") return exclude(D::realtimeExport);
    if (which == "exclude_offline") return exclude(D::offlineExport);
    if (which == "exclude_unknown_destination") return exclude(D::unknown);
    if (which == "exclude_diagnostic") return exclude(D::diagnostic);
    return false;
}
} // namespace

int main(int argc, char* argv[]) {
    if (argc == 2 && std::string_view(argv[1]) == "--emit") return emit() ? 0 : 1;
    if (argc == 3 && std::string_view(argv[1]) == "--consume" && consume(argv[2])) return 0;
    std::cerr << "APP synthetic monitor case failed: " << (argc == 3 ? argv[2] : "missing case") << '\n';
    return 1;
}
