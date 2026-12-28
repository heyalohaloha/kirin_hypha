#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
namespace hypha::signal_product
{
// Separate display-only ABI. Flag 1: readable measured value. Flag 2: line only (resolution insufficient). Flag 3: sweep tail cut, no value.
// A zero count means no observed frequency point; nominal/edges remain labels.
struct DenseSweepPoint
{
    std::uint32_t flags{}, count{};
    double nominalHz{}, loHz{}, hiHz{}, observedHz{}, gainDb{};
    double alignedPhase{}, rawPhase{}, delaySeconds{}, coherence{};
};
struct NativeDenseSweep
{
    std::uint32_t version{}, bytes{}, count{}, rate{};
    std::uint64_t run{},session{},generation{},sweepPlan{},sweepReceipt{},pinkPlan{},pinkReceipt{};
    std::array<DenseSweepPoint,241> rows{};
};
static_assert(sizeof(DenseSweepPoint)==80 && offsetof(NativeDenseSweep,rows)==72);
static_assert(sizeof(NativeDenseSweep)==19352);
}
