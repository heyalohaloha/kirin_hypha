#pragma once

#include "HyphaKeptArt.h"
#include <array>
#include <cstddef>
#include <optional>
#include <tuple>
#include <utility>

namespace hypha::text_style
{
// For UI text layout only. Kept by kept_art::memo: the keys hold fonts, so never thread_local.
// Return values by copy: a later paint or a nested layout may replace an entry.
template <class Key, class Value, std::size_t Capacity>
class PaintMemo
{
public:
    static_assert (Capacity != 0);
    template <class Compute>
    Value get (Key key, bool retain, Compute&& compute)
    {
        if (! retain) return compute();
        for (std::size_t i = 0; i < Capacity; ++i)
        {
            const auto index = (recent + Capacity - i) % Capacity;
            if (const auto& cell = entries[index]; cell && cell->first == key)
                return cell->second;
        }
        auto value = compute();
        recent = (recent + 1) % Capacity;
        entries[recent].emplace (std::move (key), value);
        return value;
    }

private:
    std::array<std::optional<std::pair<Key, Value>>, Capacity> entries;
    std::size_t recent = Capacity - 1;
};
} // namespace hypha::text_style
