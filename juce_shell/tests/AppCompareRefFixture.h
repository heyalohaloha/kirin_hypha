#pragma once
#include "../src/app_compare/AppCompareRefOutput.h"

namespace hypha::tests::app_ref
{
namespace wire = kirin::app_compare::wire;
inline constexpr wire::Identity identity {32, 19, 7, 2};
inline constexpr int frames = 64;
inline constexpr auto stereo = wire::Layout::stereoLR;
inline constexpr std::uint64_t epoch = 8;

inline bool state (app_compare::RefOutput& route, wire::State s, std::uint64_t now)
{
    std::array<std::uint8_t, wire::headerBytes + wire::controlBytes> wireFrame {};
    if (! wire::writeEnvelope (wireFrame.data(), wireFrame.size(), wire::Kind::control,
                               identity, wire::controlBytes)) return false;
    wireFrame[wire::headerBytes] = static_cast<std::uint8_t> (wire::ControlEvent::state);
    wireFrame[wire::headerBytes + 1] = static_cast<std::uint8_t> (s);
    return route.input (wireFrame.data(), wireFrame.size(), now);
}

inline bool arm (app_compare::RefOutput& route, std::uint64_t now)
{
    if (! route.armQuiescent ({ identity, 48000, 1, stereo, 100000000 }, epoch)
        || ! state (route, wire::State::audioValid, now)) return false;
    const auto match = app_compare::planMatch ({ -23, -12, 100, 100, epoch },
                                               { -29, -18, 100, 100, epoch }, epoch);
    if (match.status != app_compare::MatchStatus::ready || match.targetDb != 6.0) return false;
    const auto limited = app_compare::planMatch ({ -23, -12, 100, 100, epoch },
                                                 { -29, -2, 100, 100, epoch }, epoch);
    if (limited.status != app_compare::MatchStatus::insufficientHeadroom || limited.targetDb != 1.0
        || limited.shortfallDb() != 5.0 || ! app_compare::admissiblePlan (limited, epoch)) return false;
    route.publishMatch (app_compare::planMatch ({ -23, -12, 100, 100, epoch },
                                                { -17, -6, 100, 100, epoch }, epoch));
    return true;
}

inline bool pushSized (app_compare::RefOutput& route, std::uint64_t sequence,
                       std::uint64_t firstFrame, std::uint64_t now, std::uint32_t count,
                       std::uint32_t left = 0x3e800000u, std::uint32_t right = 0xbf000000u, bool ramp = false)
{
    if (! count || count > 2 * frames) return false;
    const std::uint32_t bytes = wire::audioHeaderBytes + count * 2 * 4;
    std::array<std::uint8_t, wire::headerBytes + wire::audioHeaderBytes + 2 * frames * 2 * 4> packet {};
    const auto size = wire::headerBytes + bytes;
    if (! wire::writeEnvelope (packet.data(), size, wire::Kind::audio, identity, bytes))
        return false;
    auto* a = packet.data() + wire::headerBytes;
    wire::store64 (a, sequence);
    wire::store64 (a + 8, firstFrame);
    wire::store64 (a + 16, now - 1);
    wire::store32 (a + 24, count);
    wire::store32 (a + 28, 48000);
    wire::store32 (a + 32, count * 2 * 4);
    wire::store32 (a + 36, 1);
    a[40] = static_cast<std::uint8_t> (stereo);
    a[41] = wire::timestampValid;
    a[42] = wire::pcmFloat32;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (ramp)
        {
            const float l = static_cast<float> (firstFrame + i + 1) / 8192.0f, r = -l;
            std::memcpy (&left, &l, sizeof l); std::memcpy (&right, &r, sizeof r);
        }
        wire::store32 (a + wire::audioHeaderBytes + i * 8, left);
        wire::store32 (a + wire::audioHeaderBytes + i * 8 + 4, right);
    }
    return route.input (packet.data(), size, now);
}

inline bool push (app_compare::RefOutput& route, std::uint64_t sequence, std::uint64_t now)
{
    return pushSized (route, sequence, (sequence - 1) * frames, now, frames);
}
}
