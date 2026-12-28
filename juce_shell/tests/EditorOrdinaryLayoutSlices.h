#pragma once
#include <array>
#include <cstddef>
#include <string_view>

namespace hypha::tests::editor_product::ordinary_layout
{
struct Slice
{
    std::string_view option;
    std::size_t presetBegin, presetEnd;
    std::size_t pageBegin, pageEnd;
};
inline constexpr std::size_t presetCount = 3, pageCount = 5;
inline constexpr auto full = Slice { {}, 0, presetCount, 0, pageCount };
inline constexpr std::array<Slice, 4> slices {{
    { "language-small", 0, 1, 0, 5 },
    { "language-middle", 1, 2, 0, 5 },
    { "language-large-meters", 2, 3, 0, 2 },
    { "language-large-analysis", 2, 3, 2, 5 },
}};
inline constexpr bool includes (const Slice& s, std::size_t preset, std::size_t page) noexcept
{ return preset >= s.presetBegin && preset < s.presetEnd && page >= s.pageBegin && page < s.pageEnd; }
inline const Slice* find (std::string_view option) noexcept
{
    for (const auto& slice : slices)
        if (option == slice.option) return &slice;
    return nullptr;
}
}
