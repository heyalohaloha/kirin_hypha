#pragma once
#include <cstdint>

namespace hypha::tests
{
// The original 145 s fixture's nominal audio progress at its fixed 48 kHz rate.
// Its real wall watchdog and the runner's 170 s cap remain independent limits.
constexpr std::uint64_t loopStallBlockBudget (unsigned frames) noexcept
{ return frames ? (145u * 48'000u + static_cast<std::uint64_t> (frames) - 1) / frames : 0; }
enum class LoopStallProgress { wait, completedBlockBudgetExhausted };
constexpr LoopStallProgress loopStallProgress (std::uint64_t done, std::uint64_t budget) noexcept
{
    return budget && done >= budget ? LoopStallProgress::completedBlockBudgetExhausted : LoopStallProgress::wait;
}
static_assert (loopStallBlockBudget (8192) == 850);
static_assert (loopStallProgress (0, 850) == LoopStallProgress::wait);
static_assert (loopStallProgress (849, 850) == LoopStallProgress::wait);
static_assert (loopStallProgress (850, 850) == LoopStallProgress::completedBlockBudgetExhausted);
static_assert (loopStallProgress (999, 850) == LoopStallProgress::completedBlockBudgetExhausted);
}
