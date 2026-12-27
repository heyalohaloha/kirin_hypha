#pragma once
#include <cstdint>

namespace hypha::live_compare
{
constexpr std::uint64_t namedMatchLimitNanos = 10'000'000'000ull;

// Message thread. A late service tick or a measurement finishing after the
// original press deadline cannot turn into an approval.
constexpr bool namedMatchWindowOpen (std::uint64_t since, std::uint64_t now) noexcept
{ return since != 0 && now >= since && now - since < namedMatchLimitNanos; }
}
