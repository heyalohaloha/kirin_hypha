#pragma once
#include <cstdint>
#include <type_traits>

namespace hypha::playback_host
{
enum class Transport : std::uint32_t { unknown, stopped, playing };
enum class Timeline : std::uint32_t { unavailable, project, renderer };

// Native-side staging value only. A renderer clock is not the position of a
// song, and absent transport is not a stop. No PPQ-to-frame approximation.
struct Observation
{
    std::int64_t projectFrame;
    std::uint32_t frames;
    std::uint32_t sampleRate;
    Transport transport;
    std::uint32_t positionValid;
    std::uint32_t offline;
};
static_assert (std::is_trivial_v<Observation> && std::is_standard_layout_v<Observation>);

enum class PcmFeed : std::uint8_t { notRequested, rejected, accepted };
enum class Admission : std::uint8_t { noPcm = 0, rejected = 1, pcm = 2 };

// Only a fully admitted native callback owns a contiguous PCM span. A
// clipped Record window is not proof of the missing callback frames.
constexpr Admission classifyAdmission (Observation host, PcmFeed feed,
                                       std::uint32_t firstAcceptedFrame,
                                       std::uint32_t acceptedFrames) noexcept
{
    if (host.transport != Transport::playing || host.offline != 0 || host.frames == 0
        || feed == PcmFeed::notRequested)
        return Admission::noPcm;
    if (feed == PcmFeed::rejected || firstAcceptedFrame != 0 || acceptedFrames != host.frames)
        return Admission::rejected;
    return Admission::pcm;
}

constexpr Observation observe (Transport transport, Timeline timeline,
                               bool hasPosition, std::int64_t position,
                               std::uint32_t frames, std::uint32_t rate,
                               bool offline) noexcept
{
    const bool projectPosition = hasPosition && timeline == Timeline::project
        && transport != Transport::unknown;
    return { projectPosition ? position : 0, frames, rate, transport,
             projectPosition ? 1u : 0u, offline ? 1u : 0u };
}
}
