#pragma once
#include <cmath>

namespace hypha::measure_face::auto_terrain_change
{
// The caller supplies only already-visible lattice cells of this observed
// run. No interpolation, hole, selected point or sound state is consulted.
template<class Point, class Lattice>
const Point* largest(const Lattice& lattice) noexcept
{
    const Point* winner = nullptr;
    double high = 0.;
    bool tied = false;
    for (const auto& row : lattice)
        for (const auto* p : row)
            if (p != nullptr && p->trial != 0 && !p->varying && std::isfinite(p->delta))
            {
                // Compare at the displayed tenth of a decibel. A zero or tie
                // cannot pick an arbitrary segment on the plot.
                const double rank = std::round(std::abs(p->delta) * 10.);
                if (!std::isfinite(rank) || rank == 0.) continue;
                if (rank > high) { high = rank; winner = p; tied = false; }
                else if (rank == high) tied = true;
            }
    return tied ? nullptr : winner;
}

struct Tag { int x {}, y {}; bool good {}; };
inline Tag place(int left, int top, int right, int bottom,
                 int x, int y, int width, int height) noexcept
{
    constexpr int gap = 7;
    if (width <= 0 || height <= 0 || x < left + gap || x >= right - gap
        || y < top + gap || y >= bottom - gap || height > bottom - top) return {};
    const int ty = y - height / 2 < top ? top : (y - height / 2 > bottom - height ? bottom - height : y - height / 2);
    if (x + gap + width <= right) return { x + gap, ty, true };
    if (x - gap - width >= left) return { x - gap - width, ty, true };
    return {};
}
}
