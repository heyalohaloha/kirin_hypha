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
