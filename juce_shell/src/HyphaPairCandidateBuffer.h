#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace hypha::pair_candidates
{
// The FFI returns only the number actually written; count == capacity is
// ambiguous, even at 512. Never advertise a full buffer as a complete list.
inline constexpr std::size_t maximumCapacity = 512;
template <class Row, class Read>
std::vector<Row> readPairRows (Read read, bool* complete = nullptr, std::size_t initialCapacity = 32)
{
    if (complete != nullptr) *complete = false;
    // The fresh pair menu already needs an inventory: starting at the bounded
    // maximum avoids repeating the underlying scans merely to grow the DTO.
    const auto first = initialCapacity == maximumCapacity ? maximumCapacity : std::size_t{32};
    for (std::size_t capacity = first;; capacity *= 2)
    {
        std::vector<Row> rows (capacity);
        const auto count = read (rows.data(), rows.size());
        rows.resize (std::min (count, capacity));
        if (count < capacity)
        {
            if (complete != nullptr) *complete = true;
            return rows;
        }
        if (capacity == maximumCapacity) return rows;
    }
}
}
