#pragma once
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

namespace hypha::state_restore
{
// XML integer attributes in old projects are written as complete decimal tokens.
// Check the entire token and the int range before using it; never let a partial
// atoi-style conversion choose a different display from its documented fallback.
constexpr std::optional<int> savedInteger (std::string_view token) noexcept
{
    constexpr auto space = [] (char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (! token.empty() && space (token.front())) token.remove_prefix (1);
    while (! token.empty() && space (token.back())) token.remove_suffix (1);
    if (token.empty()) return {};
    bool negative = token.front() == '-';
    if (negative || token.front() == '+') token.remove_prefix (1);
    if (token.empty()) return {};
    const auto limit = static_cast<std::uint64_t> (std::numeric_limits<int>::max()) + (negative ? 1u : 0u);
    std::uint64_t value = 0;
    for (char c : token)
    {
        if (c < '0' || c > '9') return {};
        const auto digit = static_cast<std::uint64_t> (c - '0');
        if (value > (limit - digit) / 10) return {};
        value = value * 10 + digit;
    }
    if (negative && value == limit) return std::numeric_limits<int>::min();
    return negative ? -static_cast<int> (value) : static_cast<int> (value);
}
}
