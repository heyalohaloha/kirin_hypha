#pragma once
#include <algorithm>
#include <cstddef>

namespace hypha::spectrum_probe
{
// Zero-weight neighbours contribute no observation. A missing contributing bin
// must never turn floor-suppressed output into a numeric zero difference.
template <class Supported>
constexpr bool numericAvailable (std::size_t lower, std::size_t upper, float blend, Supported supported)
{
    if (lower == upper || blend == 0.0f) return supported (lower);
    if (blend == 1.0f) return supported (upper);
    return supported (lower) && supported (upper);
}

// A tooltip belongs to the contributing bins from the exact painted
// readout. A zero-weight adjacent bin cannot make the visible value suspect.
template <class Trust>
constexpr auto weakestContribution (std::size_t lower, std::size_t upper, float blend, Trust trust)
{
    if (lower == upper || blend == 0.0f) return trust (lower);
    if (blend == 1.0f) return trust (upper);
    return std::min (trust (lower), trust (upper));
}
}
