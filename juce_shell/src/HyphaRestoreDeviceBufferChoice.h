#pragma once
#include <cstdint>
#include <string_view>
namespace hypha::state_restore {
inline constexpr std::uint32_t savedBufferChoice(std::string_view text) noexcept
{
    if (text.empty() || text.size()>4) return 0;
    std::uint32_t n=0;
    for (char c : text) {
        if (c<'0'||c>'9') return 0;
        n=n*10+static_cast<std::uint32_t>(c-'0');
    }
    return n<=4096?n:0;
}
}
