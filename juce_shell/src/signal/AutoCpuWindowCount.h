#pragma once

#include <cstdint>

namespace hypha::signal_product
{
inline constexpr unsigned autoCpuMaxBlocks = 200;
inline constexpr unsigned autoCpuMinBlocks = 80;
inline constexpr unsigned autoCpuWarmupBlocks = 8;
inline constexpr std::uint64_t autoCpuSyncMaxFrames = 4096;

// Exact mirror of Rust auto_cpu_expected_blocks; never infer it from the reads.
constexpr unsigned autoCpuExpectedBlocks (std::uint64_t frames, std::uint32_t block) noexcept
{
    if (! block) return 0;
    const auto complete = frames / block;
    return complete < autoCpuMinBlocks + autoCpuWarmupBlocks ? 0
        : complete > autoCpuMaxBlocks ? autoCpuMaxBlocks : static_cast<unsigned> (complete);
}
// The blocks are counted over the whole take: the sync marker, then the
// programme. Zero when the reported length cannot be this programme's take.
constexpr std::uint64_t autoCpuWindowFrames (std::uint64_t programme, double reported) noexcept
{
    if (! programme || ! (reported >= 1. && reported <= 1.e9)) return 0;
    const auto whole = static_cast<std::uint64_t> (reported);
    return static_cast<double> (whole) == reported && whole >= programme
        && whole - programme <= autoCpuSyncMaxFrames ? whole : 0;
}
constexpr bool autoCpuHasExpectedBlocks (std::uint64_t frames, std::uint32_t block, double observed) noexcept
{
    const auto expected = autoCpuExpectedBlocks (frames, block);
    return expected && observed == expected;
}
}
