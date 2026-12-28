#pragma once
#include <optional>
#include <string_view>

namespace hypha::state_restore
{
constexpr bool equalsAsciiWord (std::string_view input, std::string_view lower) noexcept
{
    if (input.size() != lower.size()) return false;
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        const auto c = input[i];
        const auto folded = c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
        if (folded != lower[i]) return false;
    }
    return true;
}
constexpr std::optional<bool> savedDisconnectFlag (std::string_view token) noexcept
{
    if (token == "1" || equalsAsciiWord (token, "true")) return true;
    if (token == "0" || equalsAsciiWord (token, "false")) return false;
    return std::nullopt;
}
}
