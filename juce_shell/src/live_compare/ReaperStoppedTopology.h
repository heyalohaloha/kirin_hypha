#pragma once
#include <cstdint>

namespace hypha::live_compare
{
// Non-RT, process local only. Combine REAPER's validated live project handle
// and its own edit revision without retaining or dereferencing the handle.
// The endpoint registry independently requires the same process, measured
// pair, format/device and an observed downstream master before reuse.
constexpr std::uint64_t reaperStoppedTopology (std::uintptr_t project, int revision) noexcept
{
    if (! project || revision < 0) return 0;
    auto stamp = static_cast<std::uint64_t> (project)
              ^ (std::uint64_t (revision) * 0x9e3779b97f4a7c15ull);
    stamp ^= stamp >> 30;
    stamp *= 0xbf58476d1ce4e5b9ull;
    stamp ^= stamp >> 27;
    stamp *= 0x94d049bb133111ebull;
    stamp ^= stamp >> 31;
    return stamp ? stamp : 1;
}
}
