#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace hypha::measure_face::plot::terrain_surface
{
struct Vertex
{
    double x {}, y {};
    float light {};
    bool operator== (const Vertex& o) const noexcept { return x == o.x && y == o.y && light == o.light; }
};
using Cell = std::array<Vertex, 4>; // Upper left, upper right, lower left, lower right in lattice order.

inline Vertex between (const Vertex& a, const Vertex& b, double t) noexcept
{
    if (t == 0.) return a;
    if (t == 1.) return b;
    // The inputs are already projected on log-Hz / dBFS / |delta|. Interpolate
    // inside their convex bounds without inventing new measurement points.
    const auto mix = [t] (double u, double v) { return std::clamp (u + (v - u) * t, std::min (u, v), std::max (u, v)); };
    return { mix (a.x, b.x), mix (a.y, b.y), float (mix (a.light, b.light)) };
}

inline Vertex sample (const Cell& c, double x, double y) noexcept
{
    return between (between (c[0], c[1], x), between (c[2], c[3], x), y);
}

// A signed secant agreement creates a shared tangent at a measured anchor.
inline double limitedTangent (double a, double b) noexcept
{
    return a * b > 0. ? std::copysign (std::min (std::abs (a), std::abs (b)), a) : 0.;
}

inline double monotoneHeight (double a, double b, double d0, double d1, double t) noexcept
{
    if (t == 0.) return a;
    if (t == 1.) return b;
    const auto d = b - a;
    const auto bound = [d] (double v) {
        return v * d > 0. ? std::copysign (std::min (std::abs (v), std::abs (d)), d) : 0.;
    };
    const auto u = t * t, v = u * t;
    const auto h = (2. * v - 3. * u + 1.) * a + (v - 2. * u + t) * bound (d0)
                 + (3. * u - 2. * v) * b + (v - u) * bound (d1);
    return std::clamp (h, std::min (a, b), std::max (a, b));
}

template<class Write>
void triangle (Vertex a, Vertex b, Vertex c, int width, int height, Write write)
{
    const auto cross = [] (const Vertex& p, const Vertex& q, double x, double y) {
        return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x);
    };
    const auto finite = [] (const Vertex& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.light);
    };
    if (width <= 0 || height <= 0 || ! finite(a) || ! finite(b) || ! finite(c)) return;
    const auto area = cross (a, b, c.x, c.y);
    if (! std::isfinite(area) || std::abs (area) < 1e-9) return;
    // Clip in floating point before converting to the pixel index. Even an
    // invalid huge projected coordinate cannot overflow an integer index.
    const auto pixel = [] (double at, int bound) {
        return static_cast<int>(std::clamp(at, 0., static_cast<double>(bound)));
    };
    const auto x0 = pixel (std::floor (std::min ({ a.x, b.x, c.x })), width);
    const auto x1 = pixel (std::ceil (std::max ({ a.x, b.x, c.x })), width);
    const auto y0 = pixel (std::floor (std::min ({ a.y, b.y, c.y })), height);
    const auto y1 = pixel (std::ceil (std::max ({ a.y, b.y, c.y })), height);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            const auto u = cross (b, c, x + .5, y + .5) / area;
            const auto v = cross (c, a, x + .5, y + .5) / area;
            const auto w = 1. - u - v;
            // Inclusive at shared edges. The same edge endpoints give the same
            // shade; at most one opaque pixel is stored, never two alpha fills.
            if (u >= -1e-9 && v >= -1e-9 && w >= -1e-9)
                write (x, y, std::clamp (float (u * a.light + v * b.light + w * c.light),
                                       std::min ({ a.light, b.light, c.light }),
                                       std::max ({ a.light, b.light, c.light })));
        }
}

template<class Write>
void rasterise (const std::vector<Cell>& cells, int width, int height, Write write)
{
    constexpr int steps = 4;
    for (const auto& c : cells)
    {
        std::array<std::array<Vertex, steps + 1>, steps + 1> mesh {};
        for (int y = 0; y <= steps; ++y)
            for (int x = 0; x <= steps; ++x)
                mesh[y][x] = sample (c, double (x) / steps, double (y) / steps);
        // Far-to-near, like the existing drawing. Tiles share vertices and have
        // continuous shading; no outlines or alpha borders are painted.
        for (int y = 0; y < steps; ++y)
            for (int x = 0; x < steps; ++x)
            {
                const auto& a = mesh[y][x];
                const auto& b = mesh[y][x + 1];
                const auto& c0 = mesh[y + 1][x];
                const auto& d = mesh[y + 1][x + 1];
                triangle (a, b, d, width, height, write);
                triangle (a, d, c0, width, height, write);
            }
    }
}
// Shade only covered samples; partial alpha softens the outline and cannot
// substitute any value for missing space. Interior pixels remain fully opaque.
template<class Write>
void rasteriseAntialiased (std::vector<Cell> cells, int width, int height, Write write)
{
    if (width <= 0 || height <= 0) return;
    constexpr int subpixels = 2;
    const int stride = width * subpixels;
    std::vector<float> coverage (std::size_t (stride) * height * subpixels, -1.f);
    for (auto& cell : cells)
        for (auto& v : cell) { v.x *= subpixels; v.y *= subpixels; }
    rasterise (cells, stride, height * subpixels, [&] (int x, int y, float light) {
        coverage[std::size_t (y) * stride + x] = light;
    });
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const auto i = std::size_t (y) * subpixels * stride + x * subpixels;
            const std::array samples { coverage[i], coverage[i + 1],
                                       coverage[i + stride], coverage[i + stride + 1] };
            float sum = 0.f;
            int n = 0;
            for (const auto sample : samples)
                if (sample >= 0.f) { sum += sample; ++n; }
            if (n > 0) write (x, y, sum / n, float (n) / samples.size());
        }
}
} // namespace hypha::measure_face::plot::terrain_surface
