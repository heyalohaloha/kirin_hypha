#pragma once
#include <cstdint>

namespace hypha::reference_audition
{
// Stack facts from an actual, single settled output path in this callback.
struct BoardRenderedGain
{
    float linear = 0.0f; // zero is no proof
    std::int64_t sourceStart = 0; // source position in the rendered host-rate grid
    std::uint64_t mapping = 0; // the mapping of that actual output path
};

struct BoardRenderStamp
{
    std::int64_t sourceStart = 0;
    std::uint64_t mapping = 0;
    std::uint32_t role = 0, clock = 0;
};
}
