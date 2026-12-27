#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>

namespace hypha
{
struct RecordWindow
{
    int start {}, end {};
    std::int64_t position {};
    std::uint64_t frames {};
};
// Native interval coordinates are signed because DAWs can have negative preroll.
// A range that cannot be represented exactly must never enter Record.
constexpr RecordWindow recordWindow (std::int64_t position, int frames,
    bool recording, bool positioned, bool hasClockEnd,
    std::int64_t clockStart, std::int64_t clockEnd) noexcept
{
    if (frames <= 0) return {0, 0, position, 0};
    if (! recording || ! positioned) return {0, frames, position, static_cast<std::uint64_t>(frames)};
    if (position > (std::numeric_limits<std::int64_t>::max)() - frames)
        return {0, 0, position, 0};
    const auto blockEnd = position + frames;
    const auto first = std::max(position, hasClockEnd ? clockStart : std::int64_t(0));
    const auto last = hasClockEnd ? std::min(blockEnd, clockEnd) : blockEnd;
    if (last <= first) return {0, 0, first, 0};
    return {static_cast<int>(first-position),static_cast<int>(last-position),first,
            static_cast<std::uint64_t>(last-first)};
}
}
