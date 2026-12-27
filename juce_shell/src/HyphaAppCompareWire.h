#pragma once

// APP v1.0. Same-user local transport contract only: authenticated
// endpoints, deadlines, and routing authorization are separate from decoding.
#include <cstddef>
#include <cstdint>
#include <limits>

namespace kirin::app_compare::wire {
constexpr std::uint16_t versionMajor = 1, versionMinor = 0;
constexpr std::size_t headerBytes = 48, audioHeaderBytes = 48, controlBytes = 8;
constexpr std::size_t extensionLimit = 256;
constexpr std::uint32_t maxFrames = 4096;
constexpr std::size_t maxPcmBytes = maxFrames * 2u * 4u;
constexpr std::size_t maxBodyBytes = audioHeaderBytes + maxPcmBytes;
constexpr std::uint32_t largestSampleBits = 0x41000000u; // 8.0f (+18 dBFS): above it the input is broken
constexpr std::uint64_t supportedRequiredFeatures = 0;
constexpr std::uint8_t pcmFloat32 = 1, timestampValid = 1, gapPresent = 2;

enum class Kind : std::uint16_t { control = 1, audio = 2 };
enum class Layout : std::uint8_t { mono = 1, stereoLR = 2 };
enum class ControlEvent : std::uint8_t { start = 1, invalidate = 2, state = 3, ack = 4 };
enum class State : std::uint8_t {
    idle, needsPermission, permissionDeniedOrRevoked, noPlayback, audioValid,
    protectedAudio, interrupted, stopped, unsupported, unknownRoute
};
enum class Cause : std::uint8_t { none, full, sequence, stale, gap, deadline, disconnected, protectedAudio, formatChanged, permission };
enum class Ack : std::uint8_t { none, received, eOutput, aRestored, directRestored };
enum class Error : std::uint8_t { none, length, version, features, requiredValue };
struct Identity {
    std::uint64_t sessionLow{}, sessionHigh{};
    std::uint32_t generation{}, formatGeneration{};
};
struct Envelope {
    Kind kind{};
    Identity identity{};
    const std::uint8_t* body{};
    std::size_t bodyBytes{};
};
struct Audio {
    Identity identity{};
    std::uint64_t sequence{}, firstFrame{}, captureNs{};
    std::uint32_t frames{}, rateHz{}, clockDomain{}, lostFrames{}, pcmBytes{};
    Layout layout{};
    bool captureTimeValid{}, hasGap{};
    const std::uint8_t* pcm{}; // Interleaved IEEE-754 float32, wire little-endian.
};
struct Control {
    Identity identity{};
    ControlEvent event{};
    State state{};
    Cause cause{};
    Ack ack{};
};

inline std::uint16_t load16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8));
}
inline std::uint32_t load32(const std::uint8_t* p) noexcept {
    return std::uint32_t(load16(p)) | (std::uint32_t(load16(p + 2)) << 16);
}
inline std::uint64_t load64(const std::uint8_t* p) noexcept {
    return std::uint64_t(load32(p)) | (std::uint64_t(load32(p + 4)) << 32);
}
inline void store16(std::uint8_t* p, std::uint16_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v); p[1] = static_cast<std::uint8_t>(v >> 8);
}
inline void store32(std::uint8_t* p, std::uint32_t v) noexcept {
    store16(p, static_cast<std::uint16_t>(v)); store16(p + 2, static_cast<std::uint16_t>(v >> 16));
}
inline void store64(std::uint8_t* p, std::uint64_t v) noexcept {
    store32(p, static_cast<std::uint32_t>(v)); store32(p + 4, static_cast<std::uint32_t>(v >> 32));
}

// Wire byte offsets (common to audio and control):
// 0 magic "SAB1", 4 major:u16, 6 minor:u16, 8 header bytes:u16, 10 kind:u16,
// 12 body bytes:u32, 16 required-feature bits:u64, 24 session low/high:u64,
// 40 generation:u32, 44 format generation:u32.
// Extensions occupy [48, header size): u16 optional-tag with bit15 set, u16 payload length,
// then opaque bytes. Tag 0x8000 is reserved; unknown mandatory tags fail closed.
inline Error decodeEnvelope(const std::uint8_t* bytes, std::size_t length, Envelope& output) noexcept {
    output = {};
    if (!bytes || length < headerBytes) return Error::length;
    if (bytes[0] != 'S' || bytes[1] != 'A' || bytes[2] != 'B' || bytes[3] != '1'
        || load16(bytes + 4) != versionMajor || load16(bytes + 6) != versionMinor) return Error::version;
    const std::size_t head = load16(bytes + 8);
    const std::size_t count = load32(bytes + 12);
    if (head < headerBytes || head > headerBytes + extensionLimit || head > length
        || count > maxBodyBytes || count != length - head) return Error::length;
    if ((load64(bytes + 16) & ~supportedRequiredFeatures) != 0) return Error::features;
    const auto kind = load16(bytes + 10);
    if (kind != static_cast<std::uint16_t>(Kind::control) && kind != static_cast<std::uint16_t>(Kind::audio))
        return Error::requiredValue;
    Identity id{load64(bytes + 24), load64(bytes + 32), load32(bytes + 40), load32(bytes + 44)};
    if ((id.sessionLow | id.sessionHigh) == 0 || id.generation == 0 || id.formatGeneration == 0)
        return Error::requiredValue;
    for (std::size_t at = headerBytes; at < head;) {
        if (head - at < 4) return Error::length;
        const auto tag = load16(bytes + at);
        const std::size_t size = load16(bytes + at + 2);
        if ((tag & 0x8000u) == 0 || tag == 0x8000u) return Error::requiredValue;
        at += 4;
        if (size > head - at) return Error::length;
        at += size;
    }
    output = {static_cast<Kind>(kind), id, bytes + head, count};
    return Error::none;
}

// Control body: event, state, reason, ACK, four reserved zero bytes.
inline Error decodeControl(const std::uint8_t* bytes, std::size_t length, Control& output) noexcept {
    output = {};
    Envelope e;
    if (const auto err = decodeEnvelope(bytes, length, e); err != Error::none) return err;
    if (e.kind != Kind::control) return Error::requiredValue;
    if (e.bodyBytes != controlBytes) return Error::length;
    const auto* p = e.body;
    if (p[0] < 1 || p[0] > 4 || p[1] > 9 || p[2] > 9 || p[3] > 4 || load32(p + 4) != 0
        || ((p[0] == static_cast<std::uint8_t>(ControlEvent::ack)) != (p[3] != 0))) return Error::requiredValue;
    output = {e.identity, static_cast<ControlEvent>(p[0]), static_cast<State>(p[1]),
              static_cast<Cause>(p[2]), static_cast<Ack>(p[3])};
    return Error::none;
}

// Audio body: 0 sequence:u64, 8 first frame:u64, 16 capture ns:u64,
// 24 frames:u32, 28 Hz:u32, 32 PCM bytes:u32, 36 clock domain:u32,
// 40 layout:u8, 41 flags:u8, 42 PCM encoding:u8, 43 reserved:u8,
// 44 lost frames:u32, 48 PCM. Sequences start at 1. A gap is explicit
// and never turns into permission evidence; the consumer invalidates E.
inline Error decodeAudio(const std::uint8_t* bytes, std::size_t length, Audio& output) noexcept {
    output = {};
    Envelope e;
    if (const auto err = decodeEnvelope(bytes, length, e); err != Error::none) return err;
    if (e.kind != Kind::audio) return Error::requiredValue;
    if (e.bodyBytes < audioHeaderBytes) return Error::length;
    const auto* p = e.body;
    Audio a{};
    a.identity = e.identity;
    a.sequence = load64(p); a.firstFrame = load64(p + 8); a.captureNs = load64(p + 16);
    a.frames = load32(p + 24); a.rateHz = load32(p + 28);
    a.pcmBytes = load32(p + 32); a.clockDomain = load32(p + 36);
    a.layout = static_cast<Layout>(p[40]); a.captureTimeValid = (p[41] & timestampValid) != 0;
    a.hasGap = (p[41] & gapPresent) != 0; a.lostFrames = load32(p + 44);
    if (a.sequence == 0 || a.frames == 0 || a.frames > maxFrames
        || a.firstFrame > std::numeric_limits<std::uint64_t>::max() - a.frames
        || (a.rateHz != 44100 && a.rateHz != 48000 && a.rateHz != 96000)
        || (a.layout != Layout::mono && a.layout != Layout::stereoLR)
        || (p[41] & ~(timestampValid | gapPresent)) != 0 || p[42] != pcmFloat32 || p[43] != 0
        || (a.captureTimeValid ? a.clockDomain == 0 : (a.clockDomain != 0 || a.captureNs != 0))
        || a.hasGap != (a.lostFrames != 0)) return Error::requiredValue;
    const std::uint32_t expected = a.frames * (a.layout == Layout::mono ? 4u : 8u);
    if (a.pcmBytes != expected || a.pcmBytes != e.bodyBytes - audioHeaderBytes) return Error::length;
    a.pcm = p + audioHeaderBytes;
    output = a;
    return Error::none;
}

// Emit framing for callers that build only their own validated body.
inline bool writeEnvelope(std::uint8_t* bytes, std::size_t length, Kind kind,
                          const Identity& id, std::uint32_t bodyBytes) noexcept {
    if (!bytes || length < headerBytes || length - headerBytes != bodyBytes || bodyBytes > maxBodyBytes
        || (kind != Kind::control && kind != Kind::audio)
        || (id.sessionLow | id.sessionHigh) == 0 || id.generation == 0 || id.formatGeneration == 0)
        return false;
    bytes[0] = 'S'; bytes[1] = 'A'; bytes[2] = 'B'; bytes[3] = '1';
    store16(bytes + 4, versionMajor); store16(bytes + 6, versionMinor);
    store16(bytes + 8, static_cast<std::uint16_t>(headerBytes));
    store16(bytes + 10, static_cast<std::uint16_t>(kind)); store32(bytes + 12, bodyBytes);
    store64(bytes + 16, supportedRequiredFeatures); store64(bytes + 24, id.sessionLow);
    store64(bytes + 32, id.sessionHigh); store32(bytes + 40, id.generation);
    store32(bytes + 44, id.formatGeneration);
    return true;
}
} // namespace kirin::app_compare::wire
