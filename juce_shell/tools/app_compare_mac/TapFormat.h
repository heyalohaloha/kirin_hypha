#pragma once
#include <cstddef>
#include <cstdint>

namespace hypha::app_compare::mac
{
struct Format
{
    std::uint32_t rate = 0;
    std::uint32_t channels = 0;
};

constexpr bool supported(Format f) noexcept
{
    return (f.rate == 44100 || f.rate == 48000 || f.rate == 96000)
        && (f.channels == 1 || f.channels == 2);
}

constexpr bool supportedBufferLayout(Format f, bool nonInterleaved, std::uint32_t buffers) noexcept
{
    return supported(f) && !nonInterleaved && buffers == 1;
}

constexpr std::uint32_t framesForBytes(Format f, std::size_t bytes) noexcept
{
    if (!supported(f) || bytes == 0)
        return 0;
    const auto frameBytes = f.channels * sizeof(float);
    constexpr std::size_t maxFrames = 4096;
    return bytes % frameBytes == 0 && bytes / frameBytes <= maxFrames
        ? static_cast<std::uint32_t>(bytes / frameBytes) : 0;
}
}
