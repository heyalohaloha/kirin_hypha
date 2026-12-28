#pragma once
#include <cstdint>

namespace hypha::time_presentation
{
// Process-local observation identity. Hidden/live/hold state is not a source identity,
// and a missing read does not turn the last matching frame into a new sample.
struct FrameSource
{
    std::uint64_t authority {}, watchGeneration {}, analysisGeneration {};
    constexpr bool matches (FrameSource other) const noexcept
    {
        return authority == other.authority && watchGeneration == other.watchGeneration
            && analysisGeneration == other.analysisGeneration;
    }
};
}
