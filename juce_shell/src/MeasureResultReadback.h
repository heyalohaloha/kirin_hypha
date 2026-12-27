#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hypha::measure_file
{
// Local publication only. A size echo cannot show the staged file contains
// the same JSON the owned SOUND/SIGNAL encoder sent. No allocations, hashes,
// protected-project data, networking, or stalled reads on the audio callback.
inline constexpr std::size_t maximumResultBytes = 16 * 1024 * 1024;

template <class Read>
bool exactStagedBytes (const std::uint8_t* expected, std::size_t length, Read&& read)
{
    if (! expected || ! length || length > maximumResultBytes) return false;
    std::array<std::uint8_t, 4096> scratch {};
    std::size_t offset = 0;
    while (offset < length)
    {
        const auto request = static_cast<int> (std::min (scratch.size(), length - offset));
        const auto got = read (scratch.data(), request);
        if (got <= 0 || got > request
            || std::memcmp (expected + offset, scratch.data(), static_cast<std::size_t> (got)) != 0)
            return false;
        offset += static_cast<std::size_t> (got);
    }
    // A stage that grew during readback must not be published with extra bytes.
    return read (scratch.data(), 1) == 0;
}
}
